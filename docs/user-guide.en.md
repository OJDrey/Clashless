# How to use Clashless

Clashless helps you build a class timetable and makes sure that no teacher, group or room ends up in two lessons at once. You do not need to know anything about programming or databases.

<!-- лише на GitHub -->
You can also open this guide in the app: *Help → User guide* or the F1 key. Українською: [user-guide.md](user-guide.md).

- [Installation](#installation)<!-- кінець -->
- [First steps](#first-steps)
- [Adding a lesson](#adding-a-lesson)
- [Building a timetable automatically](#building-a-timetable-automatically)
- [Substitutions and one-day changes](#substitutions-and-one-day-changes)
- [Printing, PDF and Excel](#printing-pdf-and-excel)
- [Backups](#backups)
- [Updating the app](#updating-the-app)
- [If something goes wrong](#if-something-goes-wrong)

<!-- лише на GitHub -->
## Installation

You need 64-bit Windows 10 (version 1809 or later) or Windows 11.

1. Open the [download page](https://github.com/OJDrey/Clashless/releases/latest) and download the file whose name ends in `Windows.exe`.
2. Run it. Windows may warn you about an unknown publisher, because the installer has no digital signature. If you downloaded the file from this page, click “More info”, allow it to run and then agree to the changes.
3. You can leave everything in the installer as it is. At the end, a Clashless icon appears on the desktop.

If you cannot install programs on the computer, download the `Windows.zip` file, unpack it and run `Clashless.exe` from the `bin` folder.
<!-- кінець -->

## First steps

When you start the app for the first time, it asks for the language, how you would like to start and the first day of term.

- Choose **Sample timetable** to look around: it has made-up groups and teachers and a finished timetable. Group SE-124 has only a curriculum, so you can try [building a timetable automatically](#building-a-timetable-automatically) on it.
- Choose **Empty timetable** if you want to enter your own data straight away.

To move from the sample to your own timetable, open *File → Start over → Empty timetable*. The app deletes everything it had, but saves a copy first. To get that data back, choose *File → Restore database from a copy*.

To change the language of the app later, open *Settings → Language (Мова)*.

Then fill in your own data:

1. *Settings → Start and end of term*. Check the first day of term: the app uses it to work out whether this is the 1st or the 2nd week.
2. *Data → Bell schedule*. Check when each period starts and ends.
3. In the same menu, fill in “Groups”, “Subjects”, “Teachers” and “Rooms”. It is worth entering the number of students in a group, so that the app can warn you when a room is too small. You can also choose a type for a room, such as a lecture hall or a computer room.
4. If you have lessons on Saturday, turn it on: *Settings → Teaching Saturdays*.
5. Add holidays and breaks in *Settings → Holidays and breaks*.

Lesson types and room types are optional. If you do not need them at all, clear the *Settings → Lesson types* and *Room types* check marks, and the app will stop showing them. Types you have already entered are kept and come back when you turn the check mark on again.

You do not have to type a long list by hand. In the window with groups, subjects, teachers or rooms, click “Export (Excel/CSV)”, add rows to the saved file and load it back with “Import (Excel/CSV)”. Records the app already has are skipped.

## Adding a lesson

![Main window with a group timetable](screenshots/guide-main-en.png)

1. Leave “Group” in the “View” field and choose the group next to it.
2. Double-click an empty cell. The day and the period are already filled in.
3. Choose a subject, a teacher and a room. The “Free” button shows the rooms nobody uses at that time.
4. If the lesson does not take place every week, choose the 1st or 2nd week in the “Week cycle” field.
5. Click “Save”.

![Window for adding a lesson](screenshots/guide-lesson-en.png)

If the teacher, group or room is busy at that time, the app explains the clash and does not save the lesson. Choose another time or room.

For a lecture attended by several groups, tick all of them in the “Groups” list. If only half of a group attends the lesson, choose a subgroup.

In the “Lesson type” field you can choose a lecture, a practical, a lab or a seminar. The lesson card then shows a label, such as “lecture”.

Once a lesson is in the timetable, you can:

- edit it with a double click;
- drag it to another day or time;
- delete it: right-click it and choose “Delete lesson”.

Ctrl+Z undoes the last action and Ctrl+Y redoes it. You can only undo what you have done since the app was started.

To see the timetable of a teacher or a room, change the “View” field.

## Building a timetable automatically

The app can place lessons by itself. For this it needs to know how many lessons per week each group should have.

1. Open *Data → Curriculum* and click “Add”.
2. Enter a group, a subject, a teacher and the number of lessons per week. The number 0.5 means a lesson every other week. If a subject has both lectures and labs, add them as separate rows with different lesson types. Add all the subjects this way.
3. Click “Build timetable”, and then “Build” in the new window.
4. Look at the result. “Another option” builds a different one, and the table shows which has fewer gaps.
5. Select the better option and click “Save to timetable”. Until then the timetable does not change.

![A timetable option that has been built](screenshots/guide-generate-en.png)

Lessons that are already in the timetable stay where they are. If a lesson could not be placed, the app tells you why.

If lessons have to take place in a computer room, for example, choose “Any (computer room)” as the room in the curriculum row. For this, each such room needs its type set in “Rooms”.

If a teacher cannot work on certain days or at certain times, open *Data → Teachers*, select the teacher, click “Preferences” and mark that time. The app never uses “Unavailable” time, and uses “Unwanted” time only when the timetable would otherwise be worse.

## Substitutions and one-day changes

When a teacher is ill or a lesson has to be moved for this week only, you do not need to change the permanent timetable. Right-click the lesson:

- “Substitute teacher” lets you choose who will teach the lesson instead. Free teachers who already teach this subject come first in the list.
- “One-day change” lets you cancel the lesson, move it or hold it in another room.

Check the date at the top of the window: the app fills in the nearest day when the lesson takes place.

The main window always shows the permanent timetable, so you will not see substitutions there. To see what will actually happen in a given week, click “Week by date” at the top right or press Ctrl+T.

![A week by date with a substitution, a cancelled lesson and a moved one](screenshots/guide-week-en.png)

You can print a notice for the board from *Data → Substitutions*. Click “Print and save” and choose the sheet for one day: it lists the substitutions as well as the moved and cancelled lessons.

## Printing, PDF and Excel

All of this is in the “File” menu. There you can print the timetable of the selected group, teacher or room or save it as a PDF, or do it for all the groups at once. If only the 1st or 2nd week is selected in the “Week” field, the file contains only those lessons.

“Export current timetable to Excel / CSV” saves a table that you can edit or print in Excel. If you need all the groups, choose “Export all group timetables to Excel / CSV”: in the Excel file, each group that has lessons gets its own sheet.

“Export to calendar” saves a file that Google Calendar, Outlook and phones can open. “Timetable page for a website” creates a web page where students choose their own group; you put it on the website yourself. After the timetable changes you need to save these files again, because they do not update by themselves.

## Backups

Once a day, when you first start the app, it copies the timetable if anything in it has changed. The last 10 copies are kept. To go back to one of them, open *File → Automatic copies*, select a date and click “Restore selected”.

These copies are on the same computer and will be lost together with its disk. So from time to time save another one to a USB drive or to the cloud: *File → Back up database*.

This is also how you move a timetable to another computer. Save a backup, install Clashless there and choose *File → Restore database from a copy*. The copy replaces the data the app had on that computer.

## Updating the app

If you installed Clashless with the installer, the app downloads new versions by itself. A new version is installed when you close the app or click “Update now”. Windows asks for permission, so agree to it. Your timetable stays after the update.

A copy from the ZIP archive has to be updated by hand: download the [new archive](https://github.com/OJDrey/Clashless/releases/latest) and unpack it. The timetable is stored separately from the app, so the new copy will find it.

You can check for updates yourself in *Settings → Updates*.

## If something goes wrong

### A lesson has disappeared from the timetable

Click “Clear filter” and choose “All weeks” in the “Week” field. Also check that the right group is selected at the top.

### There is no Saturday

Turn it on in *Settings → Teaching Saturdays*.

### The app mixes up the 1st and 2nd weeks

Check the first day of term in *Settings → Start and end of term*. The week with that date counts as the 1st week.

### The whole cycle changed after I added a lesson in the 3rd or 4th week

This is how it should work: as soon as the timetable has such a lesson, the cycle is four weeks long instead of two. If you only have two alternating weeks, do not choose the 3rd or 4th week.

### I deleted a group, teacher or subject by accident

Their lessons disappear together with them. Press Ctrl+Z in the main window straight away. If the app has been closed since then, restore an automatic copy.

### The “Save” button in the lesson window is grey

There is no group, subject, teacher, room or period at all. Add them in the “Data” menu.

### Can anyone see my timetable?

The app does not send it anywhere. It only contacts GitHub, to find and download a new version.

### What happens to the timetable if I uninstall the app?

It stays on the computer, and you will see it again after you reinstall the app.

### My question is not answered here

Describe the problem [on GitHub](https://github.com/OJDrey/Clashless/issues); you need a free account. Say what you clicked and what you saw, and attach a screenshot. The version of the app is shown in *Help → About*.
