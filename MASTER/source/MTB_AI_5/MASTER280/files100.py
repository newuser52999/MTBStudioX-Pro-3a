"""Project and export actions for the existing Live GUI."""

from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
from viewport90 import C, G, W
from workspace100 import (
    Workspace,
    summary,
    ROUTES,
    STUDIOS,
    ADAPTERS,
    PROFILES,
    SOUND,
    FILM,
    IMAGES,
    verify,
    need,
)

actions = [
    "Save checkpoint",
    "Save As",
    "Reopen",
    "Restore checkpoint",
    "Editable ZIP",
    "Asset bundle",
    "Standalone game",
    "Media",
    "SDK content",
    "Verify package",
    "Install package",
    "Save portable V9 copy",
    "Editable ZIP with preview check",
    "Restore editable ZIP to V9",
    "Export verified engine bundle",
]
suffix = {"sdr": "mp4", "pq": "mkv", "lossless": "mkv", "flac": "flac", "opus": "opus"}


def describe(value):
    if isinstance(value, tuple) and isinstance(value[0], dict):
        d, items = value
        return (
            f"V{d['format']}   •   {d['assets']} resources   •   {d['physics']} MTBX worlds   •   {d['bytes']/1048576:,.2f} MiB\n"
            + ("Preservation index verified" if d["sealed"] else "Legacy V9 project")
            + "   •   "
            + ("Playable stage" if d["playable"] else "No playable stage")
            + f"\n{len(items)} media files available"
        )
    if isinstance(value, tuple) and len(value) == 3:
        doc, label, errors = value
        return f"Recovered {label}\n{doc}\nSkipped {len(errors)} invalid checkpoints"
    if isinstance(value, tuple):
        return f"{value[0]}   •   {value[1]} files"
    if isinstance(value, dict):
        if "archive" in value and "action" in value:
            info = value["device"]
            device = (
                ("Radeon 890M" if info["backend"] == "radeon" else "CPU")
                if info
                else "No generated takes"
            )
            return f"{value['files']} files verified   •   {device}\n{value['path']}\nSHA-256  {value['archive']}"
        if "preview" in value:
            report = value["preview"]
            from review200 import LABELS

            routes = ", ".join(LABELS[item["engine"]] for item in report["items"])
            noun = "preview" if len(report["items"]) == 1 else "previews"
            device = "Radeon 890M" if report["backend"] == "radeon" else "CPU"
            if report["fallback"]:
                device += " (GPU unavailable)"
            return (
                f"Reopened the ZIP and matched {len(report['items'])} saved {noun} on {device}."
                f"\n{routes}\nSHA-256  {value['sha256']}"
            )
        if "sha256" in value:
            return (
                f"{value['entries']} files   •   {value['bytes']/1048576:,.2f} MiB\nSHA-256  {value['sha256']}\n"
                + value.get("launch", "")
            )
        if "codec_name" in value:
            return "Decoded successfully   •   " + value["codec_name"].upper()
    if isinstance(value, str) and len(value) == 33:
        return "Checkpoint verified   •   " + value
    return str(value)


class Files(W.QDialog):
    def __init__(self, parent, build, config, source=""):
        super().__init__(parent)
        self.studio = parent
        self.ws = Workspace(build, parent.m, config)
        self.pool = ThreadPoolExecutor(1)
        self.job = None
        self.last = None
        self.setWindowTitle("MTBStudioX    /    Save, Reopen and Export")
        self.setMinimumWidth(735)
        self.resize(760, 495)
        self.setModal(True)
        layout = W.QVBoxLayout(self)
        layout.setContentsMargins(22, 20, 22, 18)
        layout.setSpacing(12)
        title = W.QLabel("Save, Reopen and Export")
        title.setObjectName("brand")
        layout.addWidget(title)
        self.note = W.QLabel(
            "Select a saved V9 project or the current Studio revision. Use a new destination for each output."
        )
        self.note.setWordWrap(True)
        layout.addWidget(self.note)
        self.source = W.QLineEdit(
            source or (str(parent.m.state) if parent.m.history else "")
        )
        self.source.setPlaceholderText(
            "Select a .mtb, .mtbx, Studio80.json or package ZIP"
        )
        self.dest = W.QLineEdit()
        self.dest.setPlaceholderText(
            "New destination outside the project and Studio workspace"
        )
        self.action = W.QComboBox()
        self.action.addItems(actions)
        self.choice = W.QComboBox()
        self.resource = W.QComboBox()
        self.sdl = W.QLineEdit()
        self.sdl.setPlaceholderText("Path to x64 SDL2.dll")

        def button(text, fn):
            b = W.QPushButton(text)
            b.clicked.connect(lambda checked=False: fn())
            return b

        def row(label, *widgets):
            r = W.QHBoxLayout()
            widget = W.QWidget()
            widget.setLayout(r)
            r.setContentsMargins(0, 0, 0, 0)
            w = W.QLabel(label)
            w.setFixedWidth(98)
            r.addWidget(w)
            for index, item in enumerate(widgets):
                r.addWidget(item, 1 if not index else 0)
            layout.addWidget(widget)
            return widget

        self.current = button(
            "Current revision", lambda: self.source.setText(str(parent.m.state))
        )
        self.current.setEnabled(bool(parent.m.history))
        row("Source", self.source, button("Browse", self.browse), self.current)
        self.scan = button("Inspect", self.inspect)
        row("Operation", self.action, self.scan)
        self.preset = row("Selection", self.choice)
        self.media = row("Media", self.resource)
        self.runtime = row("Runtime", self.sdl, button("Browse", self.browse_sdl))
        self.output = row("Destination", self.dest, button("Choose", self.choose))
        self.auto = W.QCheckBox(
            "Checkpoint saved changes every 2 minutes while this window is open"
        )
        layout.addWidget(self.auto)
        self.details = W.QPlainTextEdit()
        self.details.setReadOnly(True)
        self.details.setMinimumHeight(112)
        self.details.setMaximumHeight(155)
        layout.addWidget(self.details)
        self.status = W.QLabel("Ready")
        self.status.setWordWrap(True)
        self.status.setObjectName("status")
        self.go = button("Run", self.execute)
        self.go.setObjectName("go")
        self.cancel = button("Close", self.reject)
        bar = W.QHBoxLayout()
        bar.addWidget(self.status, 1)
        bar.addWidget(self.cancel)
        bar.addWidget(self.go)
        layout.addLayout(bar)
        self.timer = C.QTimer(self)
        self.timer.timeout.connect(self.finish)
        self.clock = C.QTimer(self)
        self.clock.setInterval(120000)
        self.clock.timeout.connect(self.autosave)
        self.auto.toggled.connect(self.schedule)
        self.setStyleSheet(
            "QCheckBox::indicator{width:15px;height:15px;border:1px solid #86a7b7;border-radius:3px;background:#202e40} QCheckBox::indicator:checked{background:#68e0c5;border:2px solid #496468} QPlainTextEdit{background:#192536;color:#c5e4ef}"
        )
        self.source.textChanged.connect(self.reset)
        self.action.currentIndexChanged.connect(self.configure)
        self.choice.currentIndexChanged.connect(lambda _: self.dest.clear())
        self.configure()
        self.shortcuts = []
        for key, op in [
            ("Ctrl+S", 0),
            ("Ctrl+Shift+S", 1),
            ("Ctrl+O", 2),
            ("Ctrl+E", 4),
            ("Ctrl+Alt+S", 11),
        ]:
            cls = getattr(G, "QShortcut", None) or W.QShortcut
            shortcut = cls(G.QKeySequence(key), self)
            shortcut.activated.connect(lambda i=op: self.select(i))
            self.shortcuts.append(shortcut)

    def select(self, op):
        if self.job is not None:
            return
        self.action.setCurrentIndex(op)
        if op == 0:
            self.execute()
        elif op == 2:
            self.browse()
        else:
            self.choose()

    def schedule(self, enabled):
        if enabled:
            self.clock.start()
        else:
            self.clock.stop()

    def reset(self, *_):
        self.auto.setChecked(False)
        self.resource.clear()
        self.dest.clear()
        self.details.clear()
        self.configure()

    def configure(self, *_):
        op = self.action.currentIndex()
        self.dest.clear()
        self.choice.clear()
        versions = ["Latest verified"]
        if op == 3 and self.source.text():
            try:
                versions.extend(self.ws.revisions(Path(self.source.text())))
            except Exception as e:
                self.status.setText(str(e))
        options = {
            3: versions,
            14: list(ROUTES),
            5: ["all", *["studio-" + s for s in STUDIOS], *ROUTES],
            6: [self.ws.host, "steam-" + self.ws.host]
            + (["steam-deck"] if self.ws.host == "linux" else []),
            7: list(PROFILES),
            8: list(ADAPTERS),
        }
        self.choice.addItems(options.get(op, []))
        self.preset.setVisible(op in options)
        self.media.setVisible(op == 7)
        self.output.setVisible(op in (1, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14))
        self.runtime.setVisible(op == 6 and self.ws.host == "windows")
        self.go.setText(actions[op])
        if op == 7:
            self.status.setText("Inspect the project to list registered media.")
        elif op == 8:
            self.status.setText(
                "Unsigned content only. A native SDK build is still required."
            )
        elif op == 6:
            self.status.setText("Requires a saved single-player Platformer stage.")
        elif op == 2:
            self.status.setText(
                "Open a separate Studio revision. The source stays unchanged."
            )
        elif op == 3:
            self.status.setText(
                "Recovery uses the original source path, even when the file is missing."
            )
        elif op == 13:
            self.status.setText(
                "Select an editable ZIP and a new folder. The restored file will be Project.mtbx."
            )
        elif op == 14:
            self.status.setText(
                "Choose one engine. Its registered assets and saved preview will be checked before export."
            )
        elif op == 12:
            self.status.setText(
                "Reopen the ZIP and compare the latest saved take for each engine before publishing."
            )
        elif op == 11:
            self.status.setText(
                "Copy to a new folder as Project.mtbx. The current revision stays unchanged."
            )
        elif op == 10:
            self.status.setText("Install only trusted archives into a new directory.")
        else:
            self.status.setText("Ready")
        if op in (9, 10, 13):
            self.auto.setChecked(False)
        self.auto.setEnabled(op not in (9, 10, 13))

    def browse(self):
        file = W.QFileDialog.getOpenFileName(
            self, "Source", "", "Project or archive (*.mtb *.mtbx Studio80.json *.zip)"
        )[0]
        if file:
            self.source.setText(file)

    def browse_sdl(self):
        file = W.QFileDialog.getOpenFileName(
            self, "SDL2 runtime", "", "SDL2.dll (SDL2.dll)"
        )[0]
        if file:
            self.sdl.setText(file)

    def choose(self):
        op = self.action.currentIndex()
        folder = op in (1, 3, 10, 11, 13)
        ext = suffix.get(self.choice.currentText(), "zip") if op == 7 else "zip"
        dst = W.QFileDialog.getSaveFileName(
            self,
            "Enter a new folder name" if folder else "New output",
            "",
            "New directory (*)" if folder else "Output (*." + ext + ")",
        )[0]
        if dst:
            if not folder and not Path(dst).suffix:
                dst += "." + ext
            self.dest.setText(dst)

    def run(self, fn, done=None):
        if self.job is not None:
            return
        self.last = None
        self.setEnabled(False)
        self.status.setText("Checking local files…")
        self.done_cb = done
        self.job = self.pool.submit(fn)
        self.timer.start(30)

    def finish(self):
        if self.job is None or not self.job.done():
            return
        self.timer.stop()
        self.setEnabled(True)
        task = self.job
        self.job = None
        try:
            result = task.result()
            if self.done_cb:
                self.done_cb(result)
            self.last = result
            self.status.setText("Verified")
            self.details.setPlainText(describe(result))
        except Exception as exc:
            self.auto.setChecked(False)
            self.status.setText("Stopped")
            self.details.setPlainText(str(exc))

    def inspect(self):
        src = Path(self.source.text())

        def read():
            if src.suffix.casefold() == ".zip":
                d = verify(src)
                return (d["kind"], len(d["files"])), []
            p = self.ws.open(src)
            return summary(p), [
                a[1]
                for a in p.d["assets"]
                if Path(a[1]).suffix.lower() in SOUND | FILM | IMAGES
            ]

        def show(result):
            self.resource.clear()
            self.resource.addItems(result[1])

        self.run(read, show)

    def autosave(self):
        if self.isVisible() and self.auto.isChecked() and not self.job:
            self.execute(True)

    def execute(self, automatic=False):
        if self.job is not None:
            return
        op = 0 if automatic else self.action.currentIndex()
        src = Path(self.source.text())
        dst = Path(self.dest.text())
        choice = self.choice.currentText()
        resource = self.resource.currentText()
        dll = self.sdl.text()
        w = self.ws
        if not self.source.text() or (
            op in (1, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14) and not self.dest.text()
        ):
            self.status.setText("Choose the required paths first")
            return

        def work():
            if op == 0:
                return w.checkpoint(src)
            if op == 1:
                return w.save_as(src, dst)
            if op == 2:
                return w.reopen(src)
            if op == 3:
                return w.restore(
                    src, dst, None if choice == "Latest verified" else choice
                )
            if op == 9:
                data = verify(src)
                return data["kind"], len(data["files"])
            if op in (13, 14):
                return w.transfer(src, dst, "restore" if op == 13 else choice)
            if op == 12:
                return w.export(src, dst, "reviewed")
            if op == 11:
                return w.portable(src, dst)
            if op == 10:
                return w.install(src, dst)["kind"]
            mode = {4: "editable", 5: "assets", 6: "game", 7: "media", 8: "handoff"}[op]
            return w.export(
                src,
                dst,
                mode,
                choice,
                resource,
                Path(dll) if dll and op == 6 and w.host == "windows" else None,
            )

        def finished(result):
            if op == 2:
                self.studio.refresh()
                self.current.setEnabled(True)
                self.source.setText(str(w.m.state))
            if op == 0 and self.action.currentIndex() == 3:
                self.configure()

        self.run(work, finished)

    def done(self, code):
        if self.job is not None:
            return
        self.clock.stop()
        self.pool.shutdown()
        super().done(code)

    def closeEvent(self, event):
        if self.job is not None:
            event.ignore()
        else:
            super().closeEvent(event)
