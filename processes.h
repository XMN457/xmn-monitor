#pragma once
#include "widgets.h"

class TaskModel : public QAbstractTableModel {
  public:
    TaskModel(QObject *parent = nullptr) : QAbstractTableModel(parent) {}
    struct Row {
        Task task;
        int depth;
        bool branch;
    };
    QVector<Row> rows;
    QSet<Identity> folded;
    int key = 4, mode = 0;
    bool desc = true;
    QString filter;
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : rows.size(); }
    int columnCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : 8; }
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    void rebuild(const QList<Task> &tasks);
};

class Processes : public QFrame {
    QTableView *view;
    TaskModel *model;
    QPushButton *detail, *locate, *end;
    QLabel *empty;
    QFrame *card;
    QWidget *cardMore;
    QScrollArea *cardMoreScroll;
    QProgressBar *cardCpuBar, *cardMemoryBar;
    QLabel *cardIcon, *cardName, *cardMeta, *cardState, *cardCpu, *cardMemory, *cardDiskRead, *cardDiskWrite,
        *cardThreads, *cardNice, *cardPath, *cardPpid, *cardStarted, *cardCmdline, *cardFilesTitle;
    QListWidget *cardFiles;
    QPushButton *cardEnd, *cardClose;
    Task cardTask;
    bool cardExpanded = false;
    Sample latest;
    QList<Task> selected() const;
    void rebuild();
    void selection();
    void menu(QPoint pos);
    void fitColumns(int width);
    int widthClass = -1;
    void inspect(Task p);
    void perform(Action action, QList<Task> list);
    void updateCard();
    void placeCard();
    void setCardExpanded(bool expanded);
    void toggleCardExpanded();
    void refreshCardFiles();

  protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void resizeEvent(QResizeEvent *ev) override;

  public:
    Processes();
    std::function<void()> refresh;
    std::function<void(QString)> notify;
    std::function<void()> locateAction;
    void search(QString q);
    bool reveal(int pid);
    void inspectPid(int pid);
    void setLocating(bool on);
    void accept(const Sample &s);
};
