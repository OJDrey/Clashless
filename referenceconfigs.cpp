#include "referenceconfigs.h"
#include "language.h"
#include "databasemanager.h"
#include "groupsubjectsdialog.h"
#include "namelookup.h"
#include "teacherwishesdialog.h"

namespace {
ReferenceConfig makeConfig(const QString &title,
                           const QList<ReferenceField> &fields,
                           Entity entity,
                           std::function<QList<ReferenceRow>()> load,
                           std::function<bool(int, const QStringList &, QString &)> save)
{
    ReferenceConfig config;
    config.title = title;
    config.fields = fields;
    config.load = std::move(load);
    config.save = std::move(save);
    config.remove = [entity](int id, QString &error) {
        return DatabaseManager::instance().deleteEntity(entity, id, error);
    };
    config.usage = [entity](int id) {
        return DatabaseManager::instance().countLessons(entity, id);
    };
    config.planUsage = [entity](int id) {
        return DatabaseManager::instance().countPlanItems(entity, id);
    };
    config.changeUsage = [entity](int id) {
        return DatabaseManager::instance().countLessonChanges(entity, id);
    };
    return config;
}
}

ReferenceConfig ReferenceConfigs::groups()
{
    ReferenceConfig config = makeConfig(Lang::tr("Керування групами"),
        {{Lang::tr("Назва групи"), ReferenceField::Text}, {Lang::tr("Кількість студентів"), ReferenceField::Number, 0}},
        Entity::Group,
        [] {
            QList<ReferenceRow> rows;
            for (const auto &g : DatabaseManager::instance().getGroups())
                rows.append(ReferenceRow{g.id, {g.name, g.students > 0 ? QString::number(g.students) : QString()}});
            return rows;
        },
        [](int id, const QStringList &v, QString &error) {
            const QString count = v[1].trimmed();
            bool ok = true;
            const int students = count.isEmpty() ? 0 : count.toInt(&ok);
            if (!ok || students < 0 || students > 500) {
                error = Lang::tr("Невірна кількість студентів «%1». Вкажіть число до 500 або нічого.").arg(count);
                return false;
            }
            return DatabaseManager::instance().saveGroup(id, v[0], students, error);
        });
    config.extraText = Lang::tr("Предмети...");
    config.extraIcon = "subjects";
    config.extra = [](int id, const QString &, QWidget *parent) { GroupSubjectsDialog::showFor(id, parent); };
    return config;
}

ReferenceConfig ReferenceConfigs::subjects()
{
    return makeConfig(Lang::tr("Керування предметами"),
        {{Lang::tr("Назва предмета"), ReferenceField::Text}, {Lang::tr("Колір"), ReferenceField::Color}},
        Entity::Subject,
        [] {
            QList<ReferenceRow> rows;
            for (const auto &s : DatabaseManager::instance().getSubjects())
                rows.append(ReferenceRow{s.id, {s.name, s.colorHex}});
            return rows;
        },
        [](int id, const QStringList &v, QString &error) {
            return DatabaseManager::instance().saveSubject(id, v[0], v[1], error);
        });
}

ReferenceConfig ReferenceConfigs::teachers()
{
    ReferenceConfig config = makeConfig(Lang::tr("Керування викладачами"),
        {{Lang::tr("ПІБ викладача"), ReferenceField::Text}, {Lang::tr("Кафедра"), ReferenceField::Text}},
        Entity::Teacher,
        [] {
            QList<ReferenceRow> rows;
            for (const auto &t : DatabaseManager::instance().getTeachers())
                rows.append(ReferenceRow{t.id, {t.name, t.department}});
            return rows;
        },
        [](int id, const QStringList &v, QString &error) {
            return DatabaseManager::instance().saveTeacher(id, v[0], v[1], error);
        });
    config.substitutionUsage = [](int id) { return DatabaseManager::instance().countSubstitutions(id); };
    config.extraText = Lang::tr("Побажання...");
    config.extraIcon = "calendar";
    config.extra = [](int id, const QString &name, QWidget *parent) {
        TeacherWishesDialog::showFor(id, name, parent);
    };
    return config;
}

ReferenceConfig ReferenceConfigs::classrooms()
{
    const bool typed = DatabaseManager::instance().usesRoomTypes();
    QList<ReferenceField> fields = {{Lang::tr("Номер аудиторії"), ReferenceField::Text}, {Lang::tr("Місткість"), ReferenceField::Number}};
    if (typed) {
        ReferenceField type{Lang::tr("Тип аудиторії"), ReferenceField::Choice};
        type.source = "Тип аудиторії";
        for (const RoomType t : RoomTypes) type.choices << typeName(t);
        fields << type;
    }
    return makeConfig(Lang::tr("Керування аудиторіями"), fields, Entity::Classroom,
        [typed] {
            QList<ReferenceRow> rows;
            for (const auto &c : DatabaseManager::instance().getClassrooms()) {
                rows.append(ReferenceRow{c.id, {c.roomNumber, QString::number(c.capacity)}});
                if (typed) rows.last().values << typeName(c.type);
            }
            return rows;
        },
        [typed](int id, const QStringList &v, QString &error) {
            if (!typed) return DatabaseManager::instance().saveClassroom(id, v[0], v[1].toInt(), error);
            const auto type = NameLookup::parseType(v[2], RoomTypes);
            if (type) return DatabaseManager::instance().saveClassroom(id, v[0], v[1].toInt(), error, type);
            error = NameLookup::unknownRoomType(v[2]);
            return false;
        });
}
