"""Owner-selected local checkout, private GitHub read/fetch only.
No token files, staging, commit, checkout, push, merge, or remote execution."""
import os,re,shutil,subprocess,tempfile
from pathlib import Path

REPO="newuser52999/MTBStudioX-Pro"
URLS={"https://github.com/"+REPO,"https://github.com/"+REPO+".git","git@github.com:"+REPO+".git","ssh://git@github.com/"+REPO+".git"}
BRANCH=re.compile(r"[A-Za-z0-9][A-Za-z0-9._/-]{0,119}\Z")

class GitDesk:
    def __init__(self,worktree=None):
        self.worktree=Path(worktree).resolve() if worktree else None
    def _run(self,args,timeout=30):
        if not self.worktree or not self.worktree.is_dir():raise ValueError("Set MTB_GIT_WORKTREE to your existing private Git clone")
        exe=shutil.which("git")
        if not exe:raise ValueError("Install Git for Windows first")
        env=os.environ.copy()
        # Use the owner's normal Git credential manager/SSH identity; never
        # pass API keys, tokens or arbitrary command strings.
        for k in ("OPENAI_API_KEY","ANTHROPIC_API_KEY","GEMINI_API_KEY","DEEPSEEK_API_KEY"):
            env.pop(k,None)
        for k in tuple(env):
            if k.startswith("GIT_CONFIG_") or k in ("GIT_DIR","GIT_WORK_TREE","GIT_INDEX_FILE","GIT_OBJECT_DIRECTORY","GIT_ALTERNATE_OBJECT_DIRECTORIES"):
                env.pop(k,None)
        env.update(GIT_TERMINAL_PROMPT="0",GIT_OPTIONAL_LOCKS="0")
        with tempfile.TemporaryDirectory(prefix="mtb-empty-hooks-") as hooks:
            r=subprocess.run([exe,"-C",str(self.worktree),"-c","core.hooksPath="+hooks,
                              "-c","protocol.ext.allow=never","-c","protocol.file.allow=never",*args],
                             stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,stderr=subprocess.PIPE,
                             timeout=timeout,env=env,check=False)
        if r.returncode or len(r.stdout)>2*1024*1024:raise RuntimeError("Git operation failed; check local authentication or branch configuration")
        return r.stdout.decode("utf8","replace").strip()
    def verify(self):
        root=Path(self._run(["rev-parse","--show-toplevel"])).resolve()
        if root!=self.worktree:raise ValueError("Choose the root of the existing Git clone")
        remote=self._run(["remote","get-url","--all","origin"]).splitlines()
        if len(remote)!=1 or remote[0] not in URLS:raise ValueError("Origin must be your private MTBSTUDIOX-Pro GitHub repository")
    def status(self):
        self.verify()
        return dict(repository=REPO,branch=self._run(["rev-parse","--abbrev-ref","HEAD"]),
                    head=self._run(["rev-parse","HEAD"]),tracked_changes=len(self._run(["status","--porcelain","--untracked-files=no"]).splitlines()),
                    network=False,merged=False,pushed=False)
    def fetch(self,branch):
        if not isinstance(branch,str) or not BRANCH.fullmatch(branch) or ".." in branch or branch.endswith((".","/")) or any(x.startswith(".") or x.endswith(".lock") for x in branch.split("/")):raise ValueError("Choose one valid remote branch")
        self.verify()
        self._run(["check-ref-format","refs/heads/"+branch])
        before=self.status()
        self._run(["fetch","--no-tags","--no-recurse-submodules","--no-write-fetch-head","--no-auto-maintenance","origin","refs/heads/"+branch+":refs/remotes/origin/"+branch],timeout=120)
        after=self.status()
        if (before["head"],before["branch"],before["tracked_changes"])!=(after["head"],after["branch"],after["tracked_changes"]):raise RuntimeError("Working copy changed concurrently; review")
        return dict(after,network=True,fetched_branch=branch,remote_commit=self._run(["rev-parse","refs/remotes/origin/"+branch]))
