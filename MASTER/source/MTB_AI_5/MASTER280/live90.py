"""Single private Studio window for the existing MASTER launcher."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from viewport90 import C, G, W, View, read, compare
from prompt90 import parse, spaces, edits, normalise
from master80 import Master, need, routes, modes
from master120 import save_as, publish, extend


def combo(items):
    w = W.QComboBox()
    w.addItems(list(items))
    return w


def learned(stats):
    return "    ".join(
        f"{k}   {v['learned']} learned  " + ("fallback" if v["fallback"] else "local")
        for k, v in stats.items()
    )


class Window(W.QWidget):
    def __init__(self, args, m):
        super().__init__()
        self.args = args
        self.m = m
        if args.host:
            m.attached = Path(args.host)
        self.worker = ThreadPoolExecutor(max_workers=1)
        self.job = None
        self.pending = None
        self.files = []
        self.loading = False
        self.setWindowTitle("MTBStudioX    /    Studio")
        self.resize(1140, 740)
        self.setAcceptDrops(True)
        self.setStyleSheet("""
    QWidget{background:#151c27;color:#e1e9f3;font:14px 'Segoe UI','DejaVu Sans'}
    QLabel#brand{font-size:21px;font-weight:600}
    QLabel#status{color:#86e3d2}
    QPushButton,QLineEdit,QComboBox,QPlainTextEdit{background:#232f40;border:1px solid #36465b;border-radius:6px;padding:7px}
    QPushButton:hover{background:#35465a} QPushButton:disabled{color:#788697;background:#1c2532}
    QPushButton#go:enabled{background:#68e0c5;color:#10282a;font-weight:600}
    QLineEdit:focus,QComboBox:focus{border-color:#68e0c5} QToolTip{color:white;background:#263248}
    """)
        root = W.QVBoxLayout(self)
        root.setContentsMargins(20, 16, 20, 16)
        root.setSpacing(12)

        def row(box, *widgets):
            r = W.QHBoxLayout()
            box.addLayout(r)
            for w in widgets:
                if w is None:
                    r.addStretch()
                elif isinstance(w, str):
                    r.addWidget(W.QLabel(w))
                else:
                    r.addWidget(w)

        self.buttons = {}

        def btn(title, fn):
            w = W.QPushButton(title)
            self.buttons[title] = w
            w.clicked.connect(lambda checked=False: self.safe(fn))
            return w

        brand = W.QLabel("MTBStudioX   /   Studio")
        brand.setObjectName("brand")
        self.history = W.QLabel()
        self.space = combo(spaces)
        self.advanced = W.QCheckBox("Advanced")
        row(
            root,
            brand,
            None,
            self.space,
            self.advanced,
            self.history,
            btn("Undo", lambda: self.run(lambda: m.move(-1))),
            btn("Redo", lambda: self.run(lambda: m.move(1))),
        )
        self.source = W.QLineEdit(args.source)
        self.source.setAcceptDrops(False)
        self.source.setPlaceholderText("Drop an authorised .mtb or .mtbx project")
        row(
            root,
            self.source,
            btn("Browse", self.browse),
            btn("ReCreate", self.recreate),
            btn("Verify", lambda: self.run(m.verify)),
            btn("Export", self.export),
            btn("Open in MASTER", lambda: self.run(lambda: m.open_host(args.host))),
        )
        row(
            root,
            "Mtb Save, Reopen and Export",
            None,
            btn("Project files", self.open_files),
            btn("Save As", lambda: self.publish_copy("save")),
            btn("Editable ZIP", lambda: self.publish_copy("editable")),
            btn("Engine assets", lambda: self.publish_copy("assets")),
        )
        body = W.QHBoxLayout()
        root.addLayout(body, 1)
        side = W.QWidget()
        side.setFixedWidth(258)
        s = W.QVBoxLayout(side)
        s.setContentsMargins(0, 0, 10, 0)
        body.addWidget(side)
        self.route = combo(routes + ["all"])
        self.mode = combo(modes)
        self.mode.setCurrentText("hybrid")
        self.route.setCurrentText("stage")
        s.addWidget(W.QLabel("GENERATOR    /    LOCAL"))
        row(s, self.route, self.mode)
        self.seed = W.QLineEdit("42")
        self.size = W.QLineEdit("0.5")
        self.size.setToolTip("Character proportion from 0 to 1")
        row(s, "Seed", self.seed, "Size", self.size)
        self.sample_dialog = None
        self.sample_result = None
        if args.host:
            preview = btn("MCP preview", lambda: self.sample(False))
            preview.setToolTip(
                "Uses engine, mode, seed and Character size. No text prompt or project data."
            )
            comparison = btn("Compare", lambda: self.sample(True))
            comparison.setToolTip(
                "Native and Hybrid previews of one engine using the same seed"
            )
            row(s, preview, comparison)
            comparison.setEnabled(self.route.currentText() != "all")
            self.route.currentTextChanged.connect(
                lambda key: comparison.setEnabled(key != "all")
            )
        s.addSpacing(12)
        s.addWidget(W.QLabel("REEDIT    /    TAKE"))
        self.take = combo([])
        s.addWidget(self.take)
        self.resource = combo([])
        s.addWidget(self.resource)
        for w in (self.take, self.resource):
            w.setSizeAdjustPolicy(W.QComboBox.AdjustToMinimumContentsLengthWithIcon)
            w.setMinimumContentsLength(8)
        self.plane = combo(["Vertices", "UVs", "Faces"])
        s.addWidget(self.plane)
        self.ids = W.QLineEdit()
        self.ids.setMaxLength(480000)
        self.ids.setPlaceholderText("Indices   0,1,2")
        s.addWidget(self.ids)
        s.addWidget(btn("Replace component", self.replace))
        self.tip = W.QLabel(
            "Drag to rotate  ·  Wheel to zoom\nShift + drag to select points\nDrag on a PNG to paint a region."
        )
        self.tip.setWordWrap(True)
        s.addWidget(self.tip)
        s.addStretch()
        self.detail = W.QPlainTextEdit()
        self.detail.setReadOnly(True)
        self.detail.setMaximumHeight(128)
        s.addWidget(self.detail)
        v = W.QVBoxLayout()
        body.addLayout(v, 1)
        self.caption = W.QLabel()
        self.caption.setWordWrap(True)
        self.caption.setTextFormat(C.Qt.PlainText)
        v.addWidget(self.caption)
        self.left = View()
        self.right = View()
        self.right.hide()
        row(v, self.left, self.right)
        v.setStretch(1, 1)
        self.left.rotated.connect(self.right.pose)
        self.right.rotated.connect(self.left.pose)
        self.left.picked.connect(lambda ids: self.ids.setText(",".join(map(str, ids))))
        self.prompt = W.QLineEdit(args.prompt)
        self.prompt.setMaxLength(512)
        self.prompt.setAcceptDrops(False)
        self.prompt.setPlaceholderText(
            "generate asset hybrid seed 84 low soft calm rock   •   move selection 0.1 0 0"
        )
        self.recent = combo(
            [
                "Examples",
                "generate shape hybrid seed 81",
                "generate asset ai seed 12 low soft calm rock stone",
                "regenerate shape hybrid seed 84",
                "move selection up by 0.1",
                "make the selection 10 percent larger",
                "scale selection 1.05",
                "uv 0.01 0",
                "colour #48b7aa",
                "paint #48b7aa",
                "gain 0.8",
            ]
        )
        self.recent.setFixedWidth(155)
        row(root, "AI PROMPT", self.prompt, self.recent)
        self.status = W.QLabel("Ready")
        self.status.setObjectName("status")
        self.status.setWordWrap(True)
        self.go = btn("Apply preview", self.commit)
        self.go.setObjectName("go")
        row(
            root,
            btn("Add take", lambda: self.submit(False, True)),
            btn("Generate new", lambda: self.submit(False)),
            btn("Preview ReEdit", lambda: self.submit(True)),
            btn("Discard", self.clear),
            None,
            self.go,
        )
        root.addWidget(self.status)
        self.recent.activated.connect(
            lambda i: self.prompt.setText(self.recent.itemText(i)) if i else None
        )
        self.advanced.toggled.connect(self.layout_mode)
        self.space.currentTextChanged.connect(
            lambda t: self.route.setCurrentText(spaces[t])
        )
        self.take.currentTextChanged.connect(self.filter)
        self.resource.currentIndexChanged.connect(self.display)
        self.plane.currentIndexChanged.connect(self.display)
        for w in [self.source, self.prompt, self.seed, self.size, self.ids]:
            w.textChanged.connect(self.invalidate)
        for w in [self.mode, self.route, self.space]:
            w.currentTextChanged.connect(self.invalidate)
        self.timer = C.QTimer(self)
        self.timer.timeout.connect(self.finish)
        self.layout_mode()
        self.refresh()

    def layout_mode(self):
        for w in [self.plane, self.ids, self.detail]:
            w.setVisible(self.advanced.isChecked())
        if not self.advanced.isChecked():
            self.plane.setCurrentIndex(0)

    def safe(self, fn):
        try:
            fn()
        except Exception as e:
            self.message("Stopped · " + str(e))

    def message(self, t):
        self.status.setToolTip(t)
        self.status.setTextFormat(C.Qt.PlainText)
        self.status.setText(t[:175])

    def invalidate(self, *a):
        self.go.setEnabled(False)
        if self.pending:
            self.pending = None
            self.right.hide()
            self.detail.clear()
            self.caption.setText(self.target())
            self.message("Preview cleared · Review changes again")
            self.safe(self.show_file)

    def clear(self):
        self.invalidate()
        self.display()

    def target(self):
        return self.resource.currentData() or ""

    def plane_tag(self):
        return ("v", "vt", "f")[self.plane.currentIndex()]

    def show_file(self):
        self.left.setData(None)
        if self.target():
            self.left.setData(read(self.m.entry()[0] / self.target(), self.plane_tag()))

    def display(self, *a):
        if self.loading:
            return
        self.invalidate()
        self.ids.clear()
        self.caption.setText(
            self.target() or "Open a saved project or generate a new take"
        )
        self.safe(self.show_file)

    def filter(self, *a):
        if self.loading:
            return
        self.loading = True
        old = self.target()
        self.resource.clear()
        t = self.take.currentText()
        if t and t != "All resources":
            if len(t.split("-")) >= 2:
                self.route.setCurrentText(t.split("-")[1])
        for f in self.files:
            if t == "All resources" or f.startswith("Generated/" + t + "/"):
                self.resource.addItem(Path(f).name if t != "All resources" else f, f)
        i = self.resource.findData(old)
        if i >= 0:
            self.resource.setCurrentIndex(i)
        self.loading = False
        self.display()

    def refresh(self, inventory=None):
        self.invalidate()
        m = self.m
        old = self.take.currentText()
        self.loading = True
        self.take.clear()
        self.files = []
        if m.history:
            self.files = sorted(
                x
                for x in (
                    inventory if inventory is not None else m.s.inventory(m.entry()[0])
                )
                if not x.startswith("Preservation/")
            )
            self.take.addItems(
                sorted(
                    {
                        f.split("/")[1]
                        for f in self.files
                        if f.startswith("Generated/") and f.count("/") == 2
                    }
                )
                + ["All resources"]
            )
            if self.take.findText(old) >= 0:
                self.take.setCurrentText(old)
        self.loading = False
        self.filter()
        self.history.setText(f"Revision {m.cursor+1} / {len(m.history)}")
        for name in [
            "Verify",
            "Add take",
            "Save As",
            "Editable ZIP",
            "Engine assets",
            "Export",
            "Preview ReEdit",
            "Replace component",
            "Open in MASTER",
            "Undo",
            "Redo",
        ]:
            self.buttons[name].setEnabled(
                bool(m.history)
                and {
                    "Undo": m.cursor > 0,
                    "Redo": m.cursor + 1 < len(m.history),
                    "Open in MASTER": bool(self.args.host),
                }.get(name, True)
            )

    def run(self, fn, done=None):
        need(self.job is None, "Busy")
        self.invalidate()
        self.setEnabled(False)
        self.message("Working locally…")
        self.done = done

        def perform():
            result = fn()
            if done is not None:
                return result
            return result, (
                self.m.s.inventory(self.m.entry()[0]) if self.m.history else []
            )

        self.job = self.worker.submit(perform)
        self.timer.start(30)

    def finish(self):
        if self.job is None or not self.job.done():
            return
        self.timer.stop()
        job = self.job
        self.job = None
        self.setEnabled(True)
        try:
            result = job.result()
            if self.done:
                self.done(result)
            else:
                result, inventory = result
                self.refresh(inventory)
                self.message("Completed   ·   " + str(result or "Verified"))
                if self.m.history:
                    self.detail.setPlainText(
                        learned(
                            self.m.history[self.m.cursor]["operation"].get(
                                "results", {}
                            )
                        )
                    )
        except Exception as e:
            self.message("Stopped · " + str(e))

    def sample(self, compare):
        from bridge280 import request
        from review200 import window

        need(not self.pending, "Apply or discard the ReEdit preview first")
        seed = self.seed.text().strip()
        need(
            seed.isascii()
            and seed.isdigit()
            and len(seed) <= 10
            and int(seed) <= 4294967295,
            "Choose a preview seed from 0 to 4294967295",
        )
        args = dict(
            engine=self.route.currentText(),
            mode="compare" if compare else self.mode.currentText(),
            seed=int(seed),
            device=getattr(self.args, "preview_device", "auto"),
        )
        if args["engine"] == "character":
            value = float(self.size.text())
            need(0 <= value <= 1, "Choose a character size from 0 to 1")
            args["size"] = value
        self.sample_result = None
        if self.sample_dialog is not None:
            self.sample_dialog.close()
            self.sample_dialog = None

        def ready(pair):
            report, images = pair
            view = window(report["items"], images, report["device"], sample=report)
            view.setParent(self, view.windowFlags())
            self.sample_dialog = view
            self.sample_result = report
            view.show()
            self.message("Temporary preview   ·   Studio history unchanged")

        self.run(
            lambda: request(Path(self.args.host).resolve(), self.m.build, args), ready
        )
        self.message("Generating temporary local preview…")

    def publish_copy(self, which):
        saving = which == "save"
        route = self.route.currentText() if which == "assets" else None
        need(route != "all", "Choose one engine")
        path, _ = W.QFileDialog.getSaveFileName(
            self,
            "Mtb Save, Reopen and Export",
            "",
            "Project (*.mtbx)" if saving else "Archive (*.zip)",
        )
        if path:
            target = Path(path)
            if not target.suffix:
                target = target.with_suffix(".mtbx" if saving else ".zip")
            self.run(
                lambda: (
                    save_as(self.m, target)
                    if saving
                    else publish(self.m, target, route)
                )
            )

    def submit(self, edit, append=False):
        text = normalise(self.prompt.text())
        if edit and (
            not text
            or text.split()[0].lower()
            not in edits
            + (
                "regenerate",
                "refine",
                "generate",
                "create",
            )
        ):
            text = "regenerate " + text
        ids = (
            [int(i) for i in self.ids.text().split(",")]
            if self.ids.text().strip()
            else []
        )
        act, q = parse(
            text,
            self.route.currentText(),
            self.mode.currentText(),
            self.seed.text(),
            self.size.text(),
            (
                self.take.currentText()
                if self.take.currentText() != "All resources"
                else ""
            ),
            self.target(),
            ids,
            self.plane_tag(),
        )
        need(
            edit == (act == "edit"),
            "Use Preview ReEdit for edits and Generate new for creation",
        )
        if "mode" in q:
            self.mode.setCurrentText(q["mode"])
            self.seed.setText(str(q["seed"]))
            self.route.setCurrentText(q["take"].split("-")[1] if edit else q["route"])
        if edit:
            self.preview(q)
        elif append:
            self.run(lambda: extend(self.m, **q))
        else:
            self.run(lambda: self.m.generate(**q))

    def preview(self, q):
        plane = self.plane_tag()

        def work():
            pair = []
            report = self.m.edit(
                q,
                inspect_candidate=lambda root, changes: pair.append(
                    compare(root, changes, plane)
                ),
            )
            return report, pair[0]

        def ready(result):
            report, pair = result
            if pair:
                name, a, b = pair
                self.left.setData(a)
                self.right.setData(b)
                if self.left.bounds and self.right.bounds:
                    shared = tuple(
                        (min(a[0], b[0]), max(a[1], b[1]))
                        for a, b in zip(self.left.bounds, self.right.bounds)
                    )
                    self.left.bounds = self.right.bounds = shared
                self.right.show()
                self.caption.setText("BEFORE    /    AFTER       " + name)
            else:
                self.left.setData(None)
                self.caption.setText("Review paths in Advanced · No visual preview")
                self.advanced.setChecked(True)
            self.detail.setPlainText(
                learned(report.get("generator", {}))
                + "\nChanged\n"
                + "\n".join(report["changed"])
                + "\nAffected\n"
                + "\n".join(report["affected"])
            )
            self.pending = q, report["approval"]
            self.go.setEnabled(True)
            self.message(
                f"{len(report['changed'])} changed   ·   {report['unchanged']} unchanged   ·   Advanced shows details"
            )

        self.run(work, ready)

    def commit(self):
        need(self.pending, "Preview first")
        q, approval = self.pending
        self.run(lambda: self.m.edit(q, approval))

    def replace(self):
        need(self.target(), "Select a resource")
        file = W.QFileDialog.getOpenFileName(self, "Authorised replacement")[0]
        if file:
            self.preview(
                dict(target=self.target(), op="replace", select="whole", value=file)
            )

    def browse(self):
        file = W.QFileDialog.getOpenFileName(
            self, "Saved project", "", "Projects (*.mtb *.mtbx)"
        )[0]
        if file:
            self.source.setText(file)

    def recreate(self):
        p = self.source.text()
        self.run(lambda: self.m.recreate(p))

    def open_files(self):
        from files100 import Files
        need(self.job is None, "Finish the active operation first")
        self.invalidate()
        dialog=Files(self, getattr(self.args,"build",self.m.s.gen.parent),getattr(self.args,"config","Release"),self.source.text())
        dialog.setAttribute(C.Qt.WA_DeleteOnClose)
        self.files_window=dialog
        dialog.show()

    def export(self):
        p = W.QFileDialog.getSaveFileName(self, "New archive", "", "ZIP (*.zip)")[0]
        if p:
            self.run(lambda: self.m.export(Path(p)))

    def drop_path(self, e):
        urls = e.mimeData().urls()
        if not self.job and len(urls) == 1 and urls[0].isLocalFile():
            p = Path(urls[0].toLocalFile())
            if p.is_file() and p.suffix.lower() in (".mtb", ".mtbx"):
                return str(p)

    def dragEnterEvent(self, e):
        if self.drop_path(e):
            e.acceptProposedAction()

    def dropEvent(self, e):
        p = self.drop_path(e)
        if p:
            self.source.setText(p)
            e.acceptProposedAction()

    def closeEvent(self, e):
        if self.job is not None:
            e.ignore()
            self.message("Wait for the current job to finish")
        else:
            self.worker.shutdown()
            e.accept()


def launch(args):
    app = W.QApplication([])
    app.setStyle("Fusion")
    folder = W.QFileDialog.getExistingDirectory(
        None, "Choose a private Studio workspace"
    )
    if folder:
        win = Window(args, Master(args.build, folder, args.config))
        win.show()
        if getattr(args,"files",False): win.safe(win.open_files)
        getattr(app, "exec", None)() if hasattr(app, "exec") else app.exec_()
