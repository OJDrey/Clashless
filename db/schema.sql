PRAGMA foreign_keys = ON;

-- Типи занять: 1 - лекція, 2 - практична, 3 - лабораторна, 4 - семінар.
-- Типи аудиторій: 1 - лекційна, 2 - звичайна, 3 - комп'ютерна, 4 - лабораторія, 5 - спортзал. 0 - тип не вказано.

CREATE TABLE IF NOT EXISTS groups (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT NOT NULL UNIQUE CHECK(length(trim(name)) BETWEEN 1 AND 50),
    student_count INTEGER NOT NULL DEFAULT 0 CHECK(student_count >= 0)
);

CREATE TABLE IF NOT EXISTS teachers (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    full_name TEXT NOT NULL CHECK(length(trim(full_name)) BETWEEN 1 AND 100),
    department TEXT
);

CREATE TABLE IF NOT EXISTS classrooms (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    room_number TEXT NOT NULL UNIQUE,
    capacity INTEGER NOT NULL DEFAULT 30 CHECK(capacity > 0),
    room_type INTEGER NOT NULL DEFAULT 0 CHECK(room_type >= 0)
);

CREATE TABLE IF NOT EXISTS subjects (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT NOT NULL CHECK(length(trim(name)) BETWEEN 1 AND 100),
    color_hex TEXT DEFAULT '#4CAF50'
);

CREATE TABLE IF NOT EXISTS bells (
    pair_number INTEGER PRIMARY KEY,
    start_time TEXT NOT NULL,
    end_time TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS settings (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL
);

CREATE TABLE IF NOT EXISTS schedule (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    group_id INTEGER NOT NULL,
    subject_id INTEGER NOT NULL,
    teacher_id INTEGER NOT NULL,
    classroom_id INTEGER NOT NULL,
    day_of_week INTEGER NOT NULL CHECK(day_of_week BETWEEN 1 AND 6),
    pair_number INTEGER NOT NULL CHECK(pair_number > 0),
    week_type INTEGER NOT NULL DEFAULT 0 CHECK(week_type BETWEEN 0 AND 4),
    subgroup INTEGER NOT NULL DEFAULT 0 CHECK(subgroup >= 0),
    pinned INTEGER NOT NULL DEFAULT 0 CHECK(pinned IN (0, 1)),
    lesson_type INTEGER NOT NULL DEFAULT 0 CHECK(lesson_type >= 0),
    FOREIGN KEY(group_id) REFERENCES groups(id) ON DELETE CASCADE,
    FOREIGN KEY(subject_id) REFERENCES subjects(id) ON DELETE CASCADE,
    FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
    FOREIGN KEY(classroom_id) REFERENCES classrooms(id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS teacher_busy_times (
    teacher_id INTEGER NOT NULL,
    day_of_week INTEGER NOT NULL CHECK(day_of_week BETWEEN 1 AND 6),
    pair_number INTEGER NOT NULL CHECK(pair_number >= 0),
    unwanted INTEGER NOT NULL DEFAULT 0 CHECK(unwanted IN (0, 1)),
    PRIMARY KEY(teacher_id, day_of_week, pair_number),
    FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE
);

-- Навчальний план: скільки пар предмета потрібно групам. Кілька груп в одному рядку означають потокову пару,
-- порожня аудиторія - будь-яку, де вистачить місць, а коли вказано room_type, то лише такого типу.
CREATE TABLE IF NOT EXISTS plan_items (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    subject_id INTEGER NOT NULL,
    teacher_id INTEGER NOT NULL,
    classroom_id INTEGER,
    subgroup INTEGER NOT NULL DEFAULT 0 CHECK(subgroup >= 0),
    pairs_per_two_weeks INTEGER NOT NULL CHECK(pairs_per_two_weeks BETWEEN 1 AND 60),
    lesson_type INTEGER NOT NULL DEFAULT 0 CHECK(lesson_type >= 0),
    room_type INTEGER NOT NULL DEFAULT 0 CHECK(room_type >= 0),
    FOREIGN KEY(subject_id) REFERENCES subjects(id) ON DELETE CASCADE,
    FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
    FOREIGN KEY(classroom_id) REFERENCES classrooms(id) ON DELETE SET NULL
);

CREATE TABLE IF NOT EXISTS plan_groups (
    plan_id INTEGER NOT NULL,
    group_id INTEGER NOT NULL,
    PRIMARY KEY(plan_id, group_id),
    FOREIGN KEY(plan_id) REFERENCES plan_items(id) ON DELETE CASCADE,
    FOREIGN KEY(group_id) REFERENCES groups(id) ON DELETE CASCADE
);

-- Предмети, які має вивчати група, навіть якщо їх ще немає в плані.
CREATE TABLE IF NOT EXISTS group_subjects (
    group_id INTEGER NOT NULL,
    subject_id INTEGER NOT NULL,
    PRIMARY KEY(group_id, subject_id),
    FOREIGN KEY(group_id) REFERENCES groups(id) ON DELETE CASCADE,
    FOREIGN KEY(subject_id) REFERENCES subjects(id) ON DELETE CASCADE
);

-- Заміна викладача на одну дату: пару позначають дата, її номер і викладач за розкладом.
CREATE TABLE IF NOT EXISTS substitutions (
    lesson_date TEXT NOT NULL CHECK(lesson_date LIKE '____-__-__'),
    pair_number INTEGER NOT NULL CHECK(pair_number > 0),
    teacher_id INTEGER NOT NULL,
    substitute_id INTEGER NOT NULL CHECK(substitute_id != teacher_id),
    PRIMARY KEY(lesson_date, pair_number, teacher_id),
    UNIQUE(lesson_date, pair_number, substitute_id),
    FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
    FOREIGN KEY(substitute_id) REFERENCES teachers(id) ON DELETE CASCADE
);

-- Разова зміна пари, позначеної так само, як у заміні: без нової дати пару скасовано, інакше вказано, коли вона відбудеться.
-- Аудиторію вказано, лише якщо вона не та, що в розкладі.
CREATE TABLE IF NOT EXISTS lesson_changes (
    lesson_date TEXT NOT NULL CHECK(lesson_date LIKE '____-__-__'),
    pair_number INTEGER NOT NULL CHECK(pair_number > 0),
    teacher_id INTEGER NOT NULL,
    new_date TEXT CHECK(new_date LIKE '____-__-__'),
    new_pair INTEGER CHECK(new_pair > 0),
    classroom_id INTEGER,
    PRIMARY KEY(lesson_date, pair_number, teacher_id),
    FOREIGN KEY(teacher_id) REFERENCES teachers(id) ON DELETE CASCADE,
    FOREIGN KEY(classroom_id) REFERENCES classrooms(id) ON DELETE CASCADE,
    CHECK((new_date IS NULL) = (new_pair IS NULL)),
    CHECK(new_date IS NOT NULL OR classroom_id IS NULL)
);

-- Свята й канікули: у ці дні, разом із першим і останнім, пар немає ні в кого.
CREATE TABLE IF NOT EXISTS days_off (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    first_date TEXT NOT NULL CHECK(first_date LIKE '____-__-__'),
    last_date TEXT NOT NULL CHECK(last_date LIKE '____-__-__'),
    name TEXT NOT NULL CHECK(length(trim(name)) BETWEEN 1 AND 100),
    CHECK(last_date >= first_date)
);

CREATE UNIQUE INDEX IF NOT EXISTS uq_teachers_name ON teachers(full_name);
CREATE UNIQUE INDEX IF NOT EXISTS uq_subjects_name ON subjects(name);
CREATE UNIQUE INDEX IF NOT EXISTS uq_schedule_cell ON schedule(group_id, day_of_week, pair_number, week_type, subgroup);
CREATE INDEX IF NOT EXISTS idx_schedule_slot ON schedule(day_of_week, pair_number);
CREATE INDEX IF NOT EXISTS idx_schedule_group ON schedule(group_id);
CREATE INDEX IF NOT EXISTS idx_schedule_teacher ON schedule(teacher_id);
CREATE INDEX IF NOT EXISTS idx_schedule_room ON schedule(classroom_id);

INSERT INTO groups (name) SELECT 'КІ-106' WHERE NOT EXISTS (SELECT 1 FROM groups);
INSERT INTO bells (pair_number, start_time, end_time)
SELECT * FROM (SELECT 1, '08:30', '09:50' UNION ALL SELECT 2, '10:10', '11:30' UNION ALL SELECT 3, '11:50', '13:10'
               UNION ALL SELECT 4, '13:30', '14:50' UNION ALL SELECT 5, '15:05', '16:25')
WHERE NOT EXISTS (SELECT 1 FROM bells);
