#pragma once

#include <KSharedConfig>
#include <QSize>
#include <QObject>
#include <QQmlEngine>
#include <QHash>
#include <QUrl>
#include <QVariantMap>

// View options the user changes from the View menu, kept between sessions
// in wildosfilesrc.
class Settings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(bool showExtensions READ showExtensions WRITE setShowExtensions NOTIFY showExtensionsChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(bool detailsPane READ detailsPane WRITE setDetailsPane NOTIFY detailsPaneChanged)
    Q_PROPERTY(bool previewPane READ previewPane WRITE setPreviewPane NOTIFY previewPaneChanged)
    Q_PROPERTY(int paneWidth READ paneWidth WRITE setPaneWidth NOTIFY paneWidthChanged)
    Q_PROPERTY(bool compactView READ compactView WRITE setCompactView NOTIFY compactViewChanged)
    Q_PROPERTY(bool navigationPane READ navigationPane WRITE setNavigationPane NOTIFY navigationPaneChanged)
    Q_PROPERTY(bool statusBar READ statusBar WRITE setStatusBar NOTIFY statusBarChanged)
    Q_PROPERTY(QVariantMap columnWidths READ columnWidths WRITE setColumnWidths NOTIFY columnWidthsChanged)
    Q_PROPERTY(int sidebarWidth READ sidebarWidth WRITE setSidebarWidth NOTIFY sidebarWidthChanged)
    Q_PROPERTY(bool restoreTabs READ restoreTabs WRITE setRestoreTabs NOTIFY restoreTabsChanged)
    Q_PROPERTY(bool itemCheckBoxes READ itemCheckBoxes WRITE setItemCheckBoxes NOTIFY itemCheckBoxesChanged)
    // Click items as follows, from Windows' Folder Options: one click opens
    // and pointing selects, or a double click opens (the default).
    Q_PROPERTY(bool singleClick READ singleClick WRITE setSingleClick NOTIFY clickModeChanged)
    // With one click to open: names underlined "always" or only while the
    // pointer is on them, "hover".
    Q_PROPERTY(QString underlineTitles READ underlineTitles WRITE setUnderlineTitles NOTIFY clickModeChanged)

public:
    static Settings *instance();
    static Settings *create(QQmlEngine *, QJSEngine *);

    bool showExtensions() const { return m_showExtensions; }
    void setShowExtensions(bool on);
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool on);
    bool detailsPane() const { return m_detailsPane; }
    void setDetailsPane(bool on);
    // The Preview pane, Alt+P. It and the Details pane take the same place
    // on the right, so turning one on turns the other off, as on Windows.
    bool previewPane() const { return m_previewPane; }
    void setPreviewPane(bool on);
    // The width of whichever of the two is open.
    int paneWidth() const { return m_paneWidth; }
    void setPaneWidth(int width);
    // Show > Compact view: less space between rows in Details and List.
    bool compactView() const { return m_compactView; }
    void setCompactView(bool on);
    // Show > Navigation pane: the sidebar, on unless turned off.
    bool navigationPane() const { return m_navigationPane; }
    void setNavigationPane(bool on);
    // The status bar, which Windows switches in Folder Options.
    bool statusBar() const { return m_statusBar; }
    void setStatusBar(bool on);
    // Details' column widths in pixels, by column ("name", "col2", "col3",
    // "size" or an added column's id), the same in every folder as File
    // Explorer keeps them. A column missing here has its starting width.
    QVariantMap columnWidths() const { return m_columnWidths; }
    void setColumnWidths(const QVariantMap &widths);
    // Off unless chosen: Files then opens with the tabs its last window
    // had when it closed.
    bool restoreTabs() const { return m_restoreTabs; }
    void setRestoreTabs(bool on);
    // Show > Item check boxes: a box on each item to tick it, as on Windows.
    bool itemCheckBoxes() const { return m_itemCheckBoxes; }
    void setItemCheckBoxes(bool on);
    // KDE's own switch (kdeglobals [KDE] SingleClick), so the desktop,
    // file dialogs and KDE apps open items the same way. Settings > Mouse
    // changes it too, so it is reread whenever either file changes.
    bool singleClick() const { return m_singleClick; }
    void setSingleClick(bool on);
    QString underlineTitles() const { return m_underlineTitles; }
    void setUnderlineTitles(const QString &when);
    int sidebarWidth() const { return m_sidebarWidth; }
    void setSidebarWidth(int width);
    // The folders pinned to the sidebar, as addresses, in the order pinned.
    QStringList pinnedPlaces() const;
    void setPinnedPlaces(const QStringList &places);

    // "xlarge", "large", "icons" (medium), "small", "list", "details",
    // "tiles" or "content", remembered for each folder the way
    // Windows does, with medium icons for folders never changed.
    Q_INVOKABLE QString viewFor(const QUrl &url) const;
    Q_INVOKABLE void setViewFor(const QUrl &url, const QString &mode);
    // View > Apply to all folders and Reset all folders, as Windows' Folder
    // Options has them: the view becomes the default for every folder of the
    // same kind (photos and videos, or everything else), or every folder
    // goes back to the built-in views.
    Q_INVOKABLE void applyViewToAll(const QUrl &url, const QString &mode);
    Q_INVOKABLE void resetViews();
    // Properties > Customise > Optimise this folder for: "general",
    // "documents", "pictures", "music" or "videos". Pictures and videos
    // folders take the photos and videos default view, the rest the
    // everyday one. Folders never set go by where they are (Pictures,
    // Music...) or by a folder above them set for its subfolders too.
    Q_INVOKABLE QString folderTemplate(const QUrl &url) const;
    Q_INVOKABLE bool folderTemplateForSubfolders(const QUrl &url) const;
    Q_INVOKABLE void setFolderTemplate(const QUrl &url, const QString &kind, bool subfolders);
    // The column a folder is sorted by and which way, remembered for each
    // folder like its layout; by name, A to Z, for folders never changed.
    void sortFor(const QUrl &url, int *column, bool *descending) const;
    void setSortFor(const QUrl &url, int column, bool descending);
    // Group by, remembered for each folder like its sort: 0 for none, then
    // name, date modified, type and size.
    void groupFor(const QUrl &url, int *by, bool *descending) const;
    void setGroupFor(const QUrl &url, int by, bool descending);
    // The columns added to Details from the column header's menu.
    QStringList columnsFor(const QUrl &url) const;
    void setColumnsFor(const QUrl &url, const QStringList &columns);
    // Home: the files marked as favourites, as addresses, newest first.
    QStringList favourites() const;
    void setFavourites(const QStringList &urls);
    // Home's privacy options, as Windows' Folder Options has them.
    bool showRecent() const;
    void setShowRecent(bool on);
    bool showFrequent() const;
    void setShowFrequent(bool on);
    // How often each folder has been opened and when last, for the folders
    // Home offers as frequent.
    QHash<QString, QPair<int, qint64>> folderVisits() const;
    void setFolderVisits(const QHash<QString, QPair<int, qint64>> &visits);
    // New windows open at the size the last one was closed at, cut down
    // to the screen if that has become smaller, and maximised if the last
    // one was.
    Q_INVOKABLE QSize windowSize() const;
    Q_INVOKABLE void setWindowSize(const QSize &size);
    Q_INVOKABLE bool windowMaximised() const;
    Q_INVOKABLE void setWindowMaximised(bool on);
    // The tabs to reopen. Given out once, to the first window opened
    // without a folder of its own; later windows start at Home.
    Q_INVOKABLE QList<QUrl> takeSavedTabs();
    Q_INVOKABLE int savedTab() const;
    Q_INVOKABLE void saveTabs(const QList<QUrl> &urls, int current);

Q_SIGNALS:
    void showExtensionsChanged();
    void showHiddenChanged();
    void detailsPaneChanged();
    void previewPaneChanged();
    void paneWidthChanged();
    void compactViewChanged();
    void navigationPaneChanged();
    void statusBarChanged();
    void columnWidthsChanged();
    void sidebarWidthChanged();
    void restoreTabsChanged();
    void itemCheckBoxesChanged();
    void clickModeChanged();
    void viewsChanged();

private:
    explicit Settings(QObject *parent = nullptr);
    void write(const char *key, const QVariant &value);
    bool mediaFolder(const QUrl &url) const;
    void readClickMode();

    KSharedConfigPtr m_config;
    bool m_showExtensions = false;
    bool m_showHidden = false;
    bool m_detailsPane = false;
    bool m_previewPane = false;
    int m_paneWidth = 264;
    bool m_compactView = false;
    bool m_navigationPane = true;
    bool m_statusBar = true;
    QVariantMap m_columnWidths;
    int m_sidebarWidth = 196;
    bool m_restoreTabs = false;
    bool m_itemCheckBoxes = false;
    bool m_singleClick = false;
    QString m_underlineTitles = QStringLiteral("hover");
    bool m_tabsTaken = false;
};
