#ifndef DEMODATA_H
#define DEMODATA_H

#include <QString>

// Вигаданий розклад для знайомства з програмою: три групи з парами і четверта лише з навчальним планом,
// щоб на ній спробувати складання розкладу. Назви вибраною мовою.
namespace DemoData {

// Записує дані в порожню базу. Транзакцію відкриває той, хто викликає.
bool fill(QString &outErrorMessage);

}

#endif // DEMODATA_H
