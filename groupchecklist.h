#ifndef GROUPCHECKLIST_H
#define GROUPCHECKLIST_H

#include <QListWidget>
#include <QSet>
#include "databasemanager.h"

// Список груп із позначками. Про зміну позначки повідомляє сигнал itemChanged.
class GroupChecklist : public QListWidget {
public:
    explicit GroupChecklist(QWidget *parent = nullptr) : QListWidget(parent) {
        // Позначку перемикає клік по всьому рядку. Квадратик Qt перемикає сам, і тоді itemChanged приходить раніше за itemClicked.
        connect(this, &QListWidget::itemPressed, this, [this] { m_rowPressed = true; });
        connect(this, &QListWidget::itemChanged, this, [this] { m_rowPressed = false; });
        connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
            if (m_rowPressed) item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        });
    }

    // Позначені групи стоять першими, щоб у довгому списку їх було видно без прокрутки.
    void setGroups(const QList<GroupItem> &groups, const QSet<int> &checked) {
        clear();
        m_groups.clear();
        int checkedCount = 0;
        for (const auto &g : groups) {
            const bool isChecked = checked.contains(g.id);
            auto *item = new QListWidgetItem(g.name);
            item->setData(Qt::UserRole, g.id);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            item->setCheckState(isChecked ? Qt::Checked : Qt::Unchecked);
            insertItem(isChecked ? checkedCount++ : count(), item);
            m_groups.insert(g.id, g);
        }
        setCurrentRow(0);
    }

    QList<GroupItem> checkedGroups() const {
        QList<GroupItem> result;
        for (int i = 0; i < count(); ++i) {
            if (item(i)->checkState() == Qt::Checked) result << m_groups.value(item(i)->data(Qt::UserRole).toInt());
        }
        return result;
    }

private:
    QHash<int, GroupItem> m_groups;
    bool m_rowPressed = false;
};

#endif // GROUPCHECKLIST_H
