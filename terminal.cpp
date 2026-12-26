#include "terminal.h"
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <pty.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <vterm.h>

namespace {
constexpr int padX = 10, padY = 8, maxHistory = 1000;
const QColor termBg("#0b1220"), termFg("#dbe7f5"), borderColor("#263449");
QString shellWord(const QString &word) {
    static const QRegularExpression safe("^[A-Za-z0-9_@%+=:,./-]+$");
    if (safe.match(word).hasMatch())
        return word;
    QString quoted = word;
    quoted.replace('\'', "'\\''");
    return "'" + quoted + "'";
}
QString commandText(const QStringList &command) {
    QStringList words;
    for (const auto &word : command)
        words << shellWord(word);
    return words.join(' ');
}
QString cellsText(const VTermScreenCell *cells, int count) {
    QString line;
    for (int i = 0; i < count; ++i) {
        const auto &cell = cells[i];
        if (cell.width == 0 || cell.chars[0] == 0xffffffffu)
            continue;
        char32_t chars[VTERM_MAX_CHARS_PER_CELL + 1]{};
        int length = 0;
        for (int k = 0; k < VTERM_MAX_CHARS_PER_CELL && cell.chars[k]; ++k)
            chars[length++] = char32_t(cell.chars[k]);
        if (length)
            line += QString::fromUcs4(chars, length);
        else
            line += ' ';
    }
    while (line.endsWith(' '))
        line.chop(1);
    return line;
}
} // namespace

struct TerminalWidget::Impl {
    TerminalWidget *q = nullptr;
    VTerm *vt = nullptr;
    VTermScreen *screen = nullptr;
    VTermScreenCallbacks callbacks{};
    int master = -1;
    pid_t pid = -1;
    QSocketNotifier *notifier = nullptr;
    QTimer *reaper = nullptr;
    QFont font;
    int rows = 24, cols = 80, pixelW = 640, pixelH = 360;
    qreal cellW = 8, cellH = 16;
    bool cursorVisible = true;
    bool startedOnce = false;
    int scrollOffset = 0;
    QVector<QVector<VTermScreenCell>> history;
    QString lastError;

    explicit Impl(TerminalWidget *parent) : q(parent) {
        font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        font.setPixelSize(12);
        font.setStyleHint(QFont::Monospace);
        font.setFixedPitch(true);
        vt = vterm_new(rows, cols);
        vterm_set_utf8(vt, 1);
        screen = vterm_obtain_screen(vt);
        vterm_screen_enable_altscreen(screen, 1);
        vterm_screen_enable_reflow(screen, true);
        callbacks.settermprop = &Impl::setTermProp;
        callbacks.sb_pushline = &Impl::pushLine;
        vterm_screen_set_callbacks(screen, &callbacks, this);
        vterm_screen_reset(screen, 1);
        reaper = new QTimer(q);
        reaper->setInterval(80);
        QObject::connect(reaper, &QTimer::timeout, q, [this] { q->pollChild(); });
    }

    static int setTermProp(VTermProp prop, VTermValue *value, void *user) {
        auto *self = static_cast<Impl *>(user);
        if (prop == VTERM_PROP_CURSORVISIBLE)
            self->cursorVisible = value->boolean;
        return 1;
    }
    static int pushLine(int width, const VTermScreenCell *cells, void *user) {
        auto *self = static_cast<Impl *>(user);
        QVector<VTermScreenCell> line(width);
        if (width > 0)
            std::memcpy(line.data(), cells, sizeof(VTermScreenCell) * size_t(width));
        if (self->history.size() >= maxHistory)
            self->history.removeFirst();
        self->history.append(std::move(line));
        if (self->scrollOffset > 0)
            self->scrollOffset = qMin(self->scrollOffset + 1, self->history.size());
        return 1;
    }

    void closeMaster() {
        if (notifier) {
            notifier->setEnabled(false);
            notifier->deleteLater();
            notifier = nullptr;
        }
        if (master >= 0) {
            ::close(master);
            master = -1;
        }
    }
    void setWinsize() {
        if (master < 0)
            return;
        struct winsize ws{};
        ws.ws_row = ushort(rows);
        ws.ws_col = ushort(cols);
        ws.ws_xpixel = ushort(qMax(0, pixelW));
        ws.ws_ypixel = ushort(qMax(0, pixelH));
        ::ioctl(master, TIOCSWINSZ, &ws);
    }
    void terminate() {
        reaper->stop();
        closeMaster();
        if (pid > 0) {
            const pid_t child = pid;
            pid = -1;
            ::kill(-child, SIGHUP);
            ::kill(child, SIGTERM);
            int status = 0;
            bool reaped = false;
            for (int i = 0; i < 30; ++i) {
                pid_t r = ::waitpid(child, &status, WNOHANG);
                if (r == child || (r < 0 && errno == ECHILD)) {
                    reaped = true;
                    break;
                }
                ::usleep(10000);
            }
            if (!reaped) {
                ::kill(-child, SIGKILL);
                ::kill(child, SIGKILL);
                while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {
                }
            }
        }
    }
};

TerminalWidget::TerminalWidget(QWidget *parent) : QWidget(parent), d(std::make_unique<Impl>(this)) {
    setObjectName("packageTerminal");
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled, true);
    setMinimumSize(320, 96);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    resize(d->pixelW, d->pixelH);
}

TerminalWidget::~TerminalWidget() {
    if (d) {
        d->terminate();
        if (d->vt)
            vterm_free(d->vt);
        d->vt = nullptr;
        d->screen = nullptr;
    }
}

bool TerminalWidget::running() const {
    return d->pid > 0;
}

QString TerminalWidget::errorString() const {
    return d->lastError;
}

void TerminalWidget::applySize() {
    d->pixelW = qMax(0, width());
    d->pixelH = qMax(0, height());
    d->setWinsize();
    update();
}

void TerminalWidget::syncSize() {
    const QFontMetricsF metrics(d->font);
    d->cellW = qMax<qreal>(1.0, metrics.horizontalAdvance(QChar('M')));
    d->cellH = qMax<qreal>(1.0, metrics.lineSpacing());
    const int cols = qMax(20, int((width() - 2 * padX) / d->cellW));
    const int rows = qMax(3, int((height() - 2 * padY) / d->cellH));
    if (cols != d->cols || rows != d->rows) {
        d->cols = cols;
        d->rows = rows;
        if (d->vt)
            vterm_set_size(d->vt, rows, cols);
    }
    applySize();
}

void TerminalWidget::feed(const QByteArray &bytes) {
    if (!d || !d->vt || bytes.isEmpty())
        return;
    size_t offset = 0;
    while (offset < size_t(bytes.size())) {
        const size_t used = vterm_input_write(d->vt, bytes.constData() + offset, bytes.size() - offset);
        if (!used)
            break;
        offset += used;
    }
    vterm_screen_flush_damage(d->screen);
    update();
}

void TerminalWidget::closeMaster() {
    d->closeMaster();
}

void TerminalWidget::finishProcess(int status) {
    int code = -1;
    bool normal = false;
    if (WIFEXITED(status)) {
        normal = true;
        code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        code = WTERMSIG(status);
    }
    d->reaper->stop();
    auto callback = finished;
    update();
    if (callback)
        callback(code, normal);
}

void TerminalWidget::pollChild() {
    if (d->pid <= 0) {
        d->reaper->stop();
        return;
    }
    int status = 0;
    const pid_t result = ::waitpid(d->pid, &status, WNOHANG);
    if (result == d->pid) {
        d->pid = -1;
        finishProcess(status);
    } else if (result < 0 && errno == ECHILD) {
        d->pid = -1;
        d->reaper->stop();
    }
}

void TerminalWidget::readOutput() {
    if (d->master < 0)
        return;
    char buffer[16384];
    for (;;) {
        const ssize_t count = ::read(d->master, buffer, sizeof(buffer));
        if (count > 0) {
            feed(QByteArray(buffer, int(count)));
            continue;
        }
        if (count == 0) {
            closeMaster();
            if (d->pid > 0)
                d->reaper->start();
            return;
        }
        if (errno == EINTR)
            continue;
        if (errno == EAGAIN || errno == EWOULDBLOCK)
            return;
        if (errno == EIO)
            closeMaster();
        else
            closeMaster();
        if (d->pid > 0)
            d->reaper->start();
        return;
    }
}

bool TerminalWidget::start(const QStringList &command, QString *error, const QString &display) {
    auto fail = [&](const QString &message) {
        d->lastError = message;
        if (error)
            *error = message;
        return false;
    };
    if (running())
        return fail("内嵌终端中已有命令正在运行");
    if (command.isEmpty() || command.first().isEmpty())
        return fail("要运行的命令为空");
    d->lastError.clear();
    d->reaper->stop();
    d->closeMaster();
    syncSize();
    vterm_screen_reset(d->screen, 1);
    d->history.clear();
    d->scrollOffset = 0;
    d->cursorVisible = true;
    d->startedOnce = true;

    struct winsize ws{};
    ws.ws_row = ushort(d->rows);
    ws.ws_col = ushort(d->cols);
    ws.ws_xpixel = ushort(qMax(0, width()));
    ws.ws_ypixel = ushort(qMax(0, height()));
    int master = -1;
    const pid_t child = ::forkpty(&master, nullptr, nullptr, &ws);
    if (child < 0) {
        const QString message = "无法创建伪终端：" + QString::fromLocal8Bit(std::strerror(errno));
        feed(("\x1b[31m" + message + "\x1b[0m\r\n").toUtf8());
        return fail(message);
    }
    if (child == 0) {
        std::signal(SIGPIPE, SIG_DFL);
        std::signal(SIGINT, SIG_DFL);
        std::signal(SIGQUIT, SIG_DFL);
        std::signal(SIGTERM, SIG_DFL);
        std::signal(SIGCHLD, SIG_DFL);
        ::setenv("TERM", "xterm-256color", 1);
        ::setenv("COLORTERM", "truecolor", 1);
        QVector<QByteArray> storage;
        storage.reserve(command.size());
        for (const auto &arg : command)
            storage << arg.toLocal8Bit();
        QVector<char *> argv;
        argv.reserve(storage.size() + 1);
        for (auto &arg : storage)
            argv << arg.data();
        argv << nullptr;
        ::execvp(argv[0], argv.data());
        const QByteArray failMessage =
            "无法执行 " + storage[0] + "：" + QByteArray(std::strerror(errno)) + "\r\n";
        const ssize_t ignored = ::write(STDERR_FILENO, failMessage.constData(), size_t(failMessage.size()));
        Q_UNUSED(ignored);
        ::_exit(127);
    }
    const int flags = ::fcntl(master, F_GETFL, 0);
    if (flags >= 0)
        ::fcntl(master, F_SETFL, flags | O_NONBLOCK);
    ::fcntl(master, F_SETFD, FD_CLOEXEC);
    d->master = master;
    d->pid = child;
    d->notifier = new QSocketNotifier(master, QSocketNotifier::Read, this);
    connect(d->notifier, &QSocketNotifier::activated, this, [this] { readOutput(); });
    d->reaper->start();
    feed(("\x1b[2m$ " + (display.isEmpty() ? commandText(command) : display) + "\x1b[0m\r\n").toUtf8());
    applySize();
    return true;
}

void TerminalWidget::stop() {
    if (d && d->pid > 0) {
        d->terminate();
        update();
    }
}

void TerminalWidget::sendInterrupt() {
    sendBytes(QByteArray(1, '\x03'));
}

void TerminalWidget::sendBytes(const QByteArray &bytes) {
    if (d->master < 0)
        return;
    const char *data = bytes.constData();
    qsizetype remaining = bytes.size();
    while (remaining > 0) {
        const ssize_t written = ::write(d->master, data, size_t(remaining));
        if (written > 0) {
            data += written;
            remaining -= written;
            continue;
        }
        if (written < 0 && errno == EINTR)
            continue;
        if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            break;
        break;
    }
}

QString TerminalWidget::screenText() const {
    QStringList lines;
    for (const auto &line : d->history)
        lines << cellsText(line.constData(), line.size());
    for (int row = 0; row < d->rows; ++row) {
        QVector<VTermScreenCell> line(d->cols);
        for (int col = 0; col < d->cols; ++col)
            vterm_screen_get_cell(d->screen, VTermPos{row, col}, &line[col]);
        lines << cellsText(line.constData(), line.size());
    }
    while (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    return lines.join('\n');
}

void TerminalWidget::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    syncSize();
}

void TerminalWidget::focusInEvent(QFocusEvent *event) {
    QWidget::focusInEvent(event);
    update();
}

void TerminalWidget::focusOutEvent(QFocusEvent *event) {
    QWidget::focusOutEvent(event);
    update();
}

void TerminalWidget::mousePressEvent(QMouseEvent *event) {
    setFocus(Qt::MouseFocusReason);
    event->accept();
}

void TerminalWidget::wheelEvent(QWheelEvent *event) {
    int delta = event->angleDelta().y();
    if (delta == 0)
        delta = event->pixelDelta().y();
    if (delta == 0)
        return;
    const int step = delta > 0 ? qMax(1, delta / 120) : qMin(-1, delta / 120);
    if (step > 0)
        d->scrollOffset = qMin(d->history.size(), d->scrollOffset + step * 3);
    else
        d->scrollOffset = qMax(0, d->scrollOffset + step * 3);
    update();
    event->accept();
}

void TerminalWidget::keyPressEvent(QKeyEvent *event) {
    const int key = event->key();
    const auto mods = event->modifiers();
    if ((mods & Qt::ShiftModifier) && (key == Qt::Key_PageUp || key == Qt::Key_PageDown)) {
        const int amount = qMax(1, d->rows / 2);
        if (key == Qt::Key_PageUp)
            d->scrollOffset = qMin(d->history.size(), d->scrollOffset + amount);
        else
            d->scrollOffset = qMax(0, d->scrollOffset - amount);
        update();
        return;
    }
    if (d->master < 0 && !running()) {
        QWidget::keyPressEvent(event);
        return;
    }
    if (mods & Qt::ControlModifier) {
        if (key >= Qt::Key_A && key <= Qt::Key_Z) {
            const char code = char(key - Qt::Key_A + 1);
            sendBytes(QByteArray(1, code));
            return;
        }
        if (key == Qt::Key_Space || key == Qt::Key_2) {
            sendBytes(QByteArray(1, '\0'));
            return;
        }
    }
    if (mods & Qt::AltModifier) {
        if (key == Qt::Key_Backspace) {
            sendBytes("\x1b\x7f");
            return;
        }
        if (!event->text().isEmpty()) {
            sendBytes("\x1b" + event->text().toUtf8());
            return;
        }
    }
    QByteArray sequence;
    switch (key) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        sequence = "\r";
        break;
    case Qt::Key_Backspace:
        sequence = "\x7f";
        break;
    case Qt::Key_Tab:
        sequence = "\t";
        break;
    case Qt::Key_Backtab:
        sequence = "\x1b[Z";
        break;
    case Qt::Key_Escape:
        sequence = "\x1b";
        break;
    case Qt::Key_Up:
        sequence = "\x1b[A";
        break;
    case Qt::Key_Down:
        sequence = "\x1b[B";
        break;
    case Qt::Key_Right:
        sequence = "\x1b[C";
        break;
    case Qt::Key_Left:
        sequence = "\x1b[D";
        break;
    case Qt::Key_Home:
        sequence = "\x1b[H";
        break;
    case Qt::Key_End:
        sequence = "\x1b[F";
        break;
    case Qt::Key_Insert:
        sequence = "\x1b[2~";
        break;
    case Qt::Key_Delete:
        sequence = "\x1b[3~";
        break;
    case Qt::Key_PageUp:
        sequence = "\x1b[5~";
        break;
    case Qt::Key_PageDown:
        sequence = "\x1b[6~";
        break;
    default:
        break;
    }
    if (!sequence.isEmpty()) {
        sendBytes(sequence);
        return;
    }
    if (!(mods & (Qt::ControlModifier | Qt::MetaModifier))) {
        const QString text = event->text();
        if (!text.isEmpty() && text.at(0).unicode() >= 0x20) {
            sendBytes(text.toUtf8());
            return;
        }
    }
    event->ignore();
}

void TerminalWidget::inputMethodEvent(QInputMethodEvent *event) {
    if (!event->commitString().isEmpty())
        sendBytes(event->commitString().toUtf8());
    event->accept();
}

QVariant TerminalWidget::inputMethodQuery(Qt::InputMethodQuery query) const {
    if (query == Qt::ImEnabled)
        return true;
    if (query == Qt::ImCursorRectangle)
        return QRectF(padX, padY, d->cellW, d->cellH).toRect();
    return QWidget::inputMethodQuery(query);
}

void TerminalWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath clip;
    clip.addRoundedRect(bounds, 7, 7);
    p.fillPath(clip, termBg);
    p.setClipPath(clip);
    if (!d->startedOnce) {
        p.setPen(QColor("#94a3b8"));
        p.setFont(d->font);
        p.drawText(rect().adjusted(18, 10, -18, -10), Qt::AlignCenter | Qt::TextWordWrap,
                   "执行安装、卸载、升级等操作后，yay 将在此内嵌 PTY 终端中运行。\n"
                   "可直接在终端中键入 sudo 密码或交互确认。");
        p.setClipping(false);
        p.setPen(QPen(borderColor, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(bounds, 7, 7);
        return;
    }
    auto colorOf = [&](const VTermColor &src, bool foreground) {
        if (VTERM_COLOR_IS_DEFAULT_FG(&src) || VTERM_COLOR_IS_DEFAULT_BG(&src))
            return foreground ? termFg : termBg;
        VTermColor color = src;
        if (!VTERM_COLOR_IS_RGB(&color))
            vterm_screen_convert_color_to_rgb(d->screen, &color);
        return QColor(color.rgb.red, color.rgb.green, color.rgb.blue);
    };
    const int total = d->history.size() + d->rows;
    const int top = qMax(0, total - d->scrollOffset - d->rows);
    p.setFont(d->font);
    for (int viewRow = 0; viewRow < d->rows; ++viewRow) {
        const int line = top + viewRow;
        for (int col = 0; col < d->cols; ++col) {
            VTermScreenCell cell{};
            bool valid = false;
            if (line < d->history.size()) {
                if (col < d->history[line].size()) {
                    cell = d->history[line][col];
                    valid = true;
                }
            } else if (line < total) {
                const int screenRow = line - d->history.size();
                if (screenRow >= 0 && screenRow < d->rows)
                    valid = vterm_screen_get_cell(d->screen, VTermPos{screenRow, col}, &cell) != 0;
            }
            if (!valid || cell.width == 0 || cell.chars[0] == 0xffffffffu)
                continue;
            QColor fg = colorOf(cell.fg, true);
            QColor bg = colorOf(cell.bg, false);
            if (cell.attrs.reverse)
                std::swap(fg, bg);
            const qreal x = padX + col * d->cellW;
            const qreal y = padY + viewRow * d->cellH;
            const int span = qMax(1, int(cell.width));
            const QRectF box(x, y, span * d->cellW, d->cellH);
            p.fillRect(QRectF(x, y, d->cellW, d->cellH), bg);
            if (cell.attrs.conceal)
                continue;
            char32_t chars[VTERM_MAX_CHARS_PER_CELL + 1]{};
            int length = 0;
            for (int k = 0; k < VTERM_MAX_CHARS_PER_CELL && cell.chars[k]; ++k)
                chars[length++] = char32_t(cell.chars[k]);
            if (!length)
                continue;
            QFont f = d->font;
            f.setBold(cell.attrs.bold);
            f.setItalic(cell.attrs.italic);
            p.setFont(f);
            p.setPen(fg);
            p.drawText(box, Qt::AlignLeft | Qt::AlignVCenter, QString::fromUcs4(chars, length));
            if (cell.attrs.underline) {
                p.setPen(QPen(fg, 1));
                const qreal underlineY = y + d->cellH - 2;
                p.drawLine(QPointF(x, underlineY), QPointF(x + span * d->cellW, underlineY));
            }
            if (cell.attrs.strike) {
                p.setPen(QPen(fg, 1));
                const qreal strikeY = y + d->cellH * 0.55;
                p.drawLine(QPointF(x, strikeY), QPointF(x + span * d->cellW, strikeY));
            }
        }
    }
    if (d->scrollOffset == 0 && d->cursorVisible && d->vt) {
        VTermPos cursor{};
        vterm_state_get_cursorpos(vterm_obtain_state(d->vt), &cursor);
        if (cursor.row >= 0 && cursor.row < d->rows && cursor.col >= 0 && cursor.col < d->cols) {
            const QRectF caret(padX + cursor.col * d->cellW, padY + cursor.row * d->cellH, d->cellW,
                               d->cellH);
            if (hasFocus()) {
                p.fillRect(caret, QColor("#60a5fa"));
            } else {
                p.setPen(QPen(QColor("#60a5fa"), 1));
                p.setBrush(Qt::NoBrush);
                p.drawRect(caret.adjusted(0.5, 0.5, -0.5, -0.5));
            }
        }
    }
    if (!d->history.isEmpty()) {
        const qreal trackHeight = height() - 2 * padY;
        const qreal thumbHeight = qMax<qreal>(18, trackHeight * d->rows / (d->rows + d->history.size()));
        const qreal maxScroll = qMax(1, d->history.size());
        const qreal thumbY = padY + (trackHeight - thumbHeight) * (d->scrollOffset / maxScroll);
        p.fillRect(QRectF(width() - 5, thumbY, 2.5, thumbHeight), QColor(148, 163, 184, 120));
    }
    p.setClipping(false);
    p.setPen(QPen(hasFocus() ? QColor("#3b82f6") : borderColor, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(bounds, 7, 7);
}
