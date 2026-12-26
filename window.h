#pragma once
#include "processes.h"
#include "tools.h"
#include "power.h"
#include "packages.h"

class Window : public QMainWindow {
  public:
    explicit Window();
    void showWindow();
    bool hasData() const { return latest.cpu >= 0; }
    void navigate(int index);

  protected:
    void closeEvent(QCloseEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;

  private:
    QSettings settings;
    History history;
    std::shared_ptr<Collector> collector = std::make_shared<Collector>();
    QFutureWatcher<Sample> poll;
    QTimer timer, flash;
    PowerSession power;
    bool paused = false, reset = false, record = true, background = false, locating = false;
    int page = 0, interval = 1000;
    Sample latest;
    QSystemTrayIcon *tray = nullptr;
    QStackedWidget *pages;
    QList<QPushButton *> nav;
    QLineEdit *search, *filePath;
    QPushButton *run, *pause, *reload, *apply, *browse, *folder, *stopPower, *removeStartupButton;
    QLabel *title, *count, *status, *footer, *now, *flashText;
    QScrollArea *tiles;
    QBoxLayout *strip;
    QVBoxLayout *body;
    QHBoxLayout *performanceRow;
    QList<Tile *> cards;
    Tile *active = nullptr;
    Processes *processes;
    Packages *packages;
    Chart *graph, *past;
    QLabel *device, *resourceTitle, *moment, *historyNote;
    CoreGrid *cores;
    DetailGrid *details;
    QScrollArea *coreBox;
    QFrame *cpuMode;
    QButtonGroup *cpuButtons;
    QComboBox *range, *historyMetric, *scope;
    QTableWidget *ranking, *records;
    qint64 selection = 0;
    QLabel *toolNote;
    int request = 0;
    void shell();
    QWidget *performance();
    QWidget *archive();
    QWidget *utilities();
    QWidget *preferences();
    void sample();
    void render(Sample s);
    void syncCards();
    void moveCards(bool sidebar);
    void togglePower();
    void historyChoices();
    void showPerformance();
    void showHistory();
    void populateRecords();
    void filter();
    void toolAction();
    void deleteStartups();
    void updateAction();
    void locateProcess();
    void setPath(const QString &path);
    void newTask();
    void liveStatus();
    void notify(QString message);
    void initTray();
};
