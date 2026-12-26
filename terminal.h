#pragma once
#include <QtWidgets>
#include <functional>
#include <memory>

class TerminalWidget : public QWidget {
  public:
    explicit TerminalWidget(QWidget *parent = nullptr);
    ~TerminalWidget() override;
    bool start(const QStringList &command, QString *error = nullptr, const QString &display = {});
    void stop();
    void sendInterrupt();
    bool running() const;
    QString screenText() const;
    QString errorString() const;
    std::function<void(int code, bool normal)> finished;

  protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

  private:
    struct Impl;
    std::unique_ptr<Impl> d;
    void feed(const QByteArray &bytes);
    void readOutput();
    void pollChild();
    void closeMaster();
    void finishProcess(int status);
    void sendBytes(const QByteArray &bytes);
    void syncSize();
    void applySize();
};
