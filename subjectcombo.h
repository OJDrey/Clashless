#ifndef SUBJECTCOMBO_H
#define SUBJECTCOMBO_H

#include <QComboBox>
#include "language.h"
#include <QStandardItemModel>
#include "curriculum.h"

// Вибір предмета: спершу предмети позначених груп, під заголовком «Інші предмети» решта. Вибрати можна будь-який.
class SubjectCombo : public QComboBox {
public:
    explicit SubjectCombo(QWidget *parent = nullptr) : QComboBox(parent) {
        connect(this, &QComboBox::activated, this, [this] { m_chosen = true; });
    }

    void setSubjects(const QList<SubjectItem> &subjects, const GroupSubjects &ofGroups) {
        m_subjects = subjects;
        m_ofGroups = ofGroups;
        fill({});
    }

    void choose(int subjectId) {
        const int index = findData(subjectId);
        if (index < 0) return;
        setCurrentIndex(index);
        m_chosen = true;
    }

    // Вибраний предмет лишається, хоч би які групи позначили потім.
    void setGroups(const QList<int> &groupIds) {
        const QSet<int> first = Curriculum::commonSubjects(m_ofGroups, groupIds);
        if (first != m_first) fill(first);
    }

private:
    void fill(const QSet<int> &first) {
        const int current = m_chosen ? currentData().toInt() : 0;
        m_first = first;
        clear();
        for (const auto &s : m_subjects) {
            if (first.contains(s.id)) addItem(s.name, s.id);
        }
        const int top = count();
        if (top > 0 && top < m_subjects.size()) {
            addItem(Lang::tr("Інші предмети"));
            qobject_cast<QStandardItemModel *>(model())->item(top)->setFlags(Qt::NoItemFlags);
        }
        for (const auto &s : m_subjects) {
            if (!first.contains(s.id)) addItem(s.name, s.id);
        }
        setCurrentIndex(qMax(0, findData(current)));
    }

    QList<SubjectItem> m_subjects;
    GroupSubjects m_ofGroups;
    QSet<int> m_first;
    bool m_chosen = false;
};

#endif // SUBJECTCOMBO_H
