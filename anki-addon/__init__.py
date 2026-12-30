"""Tools > Import from Kioku (3DS)."""
from aqt import mw
from aqt.operations import QueryOp
from aqt.qt import QAction, qconnect
from aqt.utils import getFile, showInfo, showWarning

from .merge import NotKioku, Result, merge


def report(r: Result) -> str:
    lines = [f"Cards that took the progress of your 3DS: {r.updated}", f"Reviews added to the history: {r.reviews}", f"New cards, with their progress: {r.new_cards}"]
    if r.kept:
        lines.append(f"Cards you studied in Anki after the 3DS, so Anki's progress was kept: {r.kept}")
    if r.filtered:
        lines.append(f"Cards left alone because they are in a filtered deck: {r.filtered}")
    if r.future:
        lines.append(f"Cards left out because they were answered in the future: {r.future}. Check the date and time of your 3DS.")
    return "\n".join(lines)


def import_from(path: str) -> None:
    folder = mw.pm.backupFolder()

    def work(col) -> Result:
        col.create_backup(backup_folder=folder, force=True, wait_for_completion=True)
        return merge(col, path)

    def done(result: Result) -> None:
        mw.reset()
        showInfo(report(result), title="Kioku")

    def failed(error: Exception) -> None:
        mw.reset()
        if isinstance(error, NotKioku):
            showWarning(str(error), title="Kioku")
        else:
            raise error

    QueryOp(parent=mw, op=work, success=done).failure(failed).with_progress("Reading your 3DS progress…").run_in_background()


def ask() -> None:
    if mw.col:
        getFile(mw, "The file from 3ds/kioku/to-anki", import_from, filter="Kioku (*.apkg)", key="kioku")


action = QAction("Import from Kioku (3DS)…", mw)
qconnect(action.triggered, ask)
mw.form.menuTools.addAction(action)
