#pragma once
#include "terminal.h"
#include "widgets.h"
#include <functional>

struct InstalledPackage {
    QString name, version;
    bool aur = false;
};
struct PackageUpdate {
    QString name, currentVersion, newVersion;
    bool aur = false;
};
struct SearchPackage {
    QString name, version, repository, description;
    bool installed = false, aur = false;
};
struct PackageSnapshot {
    QList<InstalledPackage> installed;
    QList<PackageUpdate> updates;
    QString installedError, updatesError;
};
struct SearchResponse {
    QList<SearchPackage> items;
    QString error;
};
enum class PackageAction { Install, Remove, Upgrade, UpgradeSystem, UpgradeAur, RefreshDatabase, CleanCache };

bool validPackageName(const QString &name);
QString packageSource(bool aur, const QString &repository = {});
QStringList packageCommand(PackageAction action, const QStringList &packages = {});
QString packageCommandText(const QStringList &command);
QSet<QString> parseForeignPackages(const QString &output);
QList<InstalledPackage> parseInstalledPackages(const QString &output, const QSet<QString> &foreign = {});
QList<PackageUpdate> parsePackageUpdates(const QString &output, const QSet<QString> &foreign = {});
QList<SearchPackage> parsePackageSearch(const QString &output);
PackageSnapshot readLocalPackages();
SearchResponse searchPackages(const QString &query);

class Packages : public QFrame {
    QButtonGroup *tabs = nullptr;
    QPushButton *tabButtons[3]{},
        *refreshButton = nullptr, *searchButton = nullptr, *installButton = nullptr, *upgradeButton = nullptr,
        *uninstallButton = nullptr, *upgradeSystemButton = nullptr, *upgradeAurButton = nullptr,
        *refreshDbButton = nullptr, *cleanCacheButton = nullptr, *interruptButton = nullptr;
    QLineEdit *searchInput = nullptr;
    QComboBox *sourceFilter = nullptr;
    QLabel *statusLabel = nullptr, *terminalStatus = nullptr;
    QTableWidget *table = nullptr;
    TerminalWidget *terminal = nullptr;
    PackageSnapshot snapshot;
    QList<SearchPackage> searchResults;
    bool snapshotLoaded = false, loading = false, searching = false, searchDone = false;
    int searchToken = 0, currentTab = 0;
    QString searchError, searchQuery;

    void setTab(int index);
    void refreshLists();
    void performSearch();
    bool sourceMatches(bool aur) const;
    QString sourceFilterName() const;
    void rebuildTable();
    void updateStatus();
    void updateActions();
    void runAction(const QStringList &command);
    void requestPackages(PackageAction action, const QString &title, const QString &detail,
                         const QString &yesText);
    bool confirmCommand(const QString &title, const QString &detail, const QString &yesText,
                        const QStringList &command);
    QStringList selectedPackages() const;

  public:
    explicit Packages(QWidget *parent = nullptr);
    std::function<PackageSnapshot()> loader;
    std::function<SearchResponse(const QString &)> searchLoader;
    std::function<QStringList(const QStringList &)> commandWrap;
};
