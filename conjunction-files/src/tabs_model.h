#pragma once

#include <QAbstractListModel>
#include <QStringList>
#include "files_model.h"

class ColumnBrowserModel;

// The open tabs. One folder is loaded at a time: switching tabs puts the folder, history and
// search of the old tab away and takes out those of the new one, so extra tabs cost nothing.
class TabsModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentIndexChanged)

public:
    enum Roles {
        TitleRole = Qt::UserRole + 1,
        PathRole
    };

    TabsModel(FilesModel *files, ColumnBrowserModel *columns, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const;
    int currentIndex() const;

    // Without a path the new tab shows the home folder. Returns its position, or -1.
    Q_INVOKABLE int openTab(const QString &path = QString(), bool switchToIt = true);
    // False when it is the only tab; closing the window is up to the caller.
    Q_INVOKABLE bool closeTab(int index);
    Q_INVOKABLE void activate(int index);
    Q_INVOKABLE void activateNext();
    Q_INVOKABLE void activatePrevious();

signals:
    void countChanged();
    void currentIndexChanged();

private:
    struct Tab {
        QString path;
        FilesModel::State state;
        QStringList columns;
    };

    void show(int index);
    void onPathChanged();

    FilesModel *m_files;
    ColumnBrowserModel *m_columns;
    QList<Tab> m_tabs;
    int m_current = 0;
};
