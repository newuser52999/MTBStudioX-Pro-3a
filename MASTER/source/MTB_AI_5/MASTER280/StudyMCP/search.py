"""In-memory BM25 from MTB_Search500. No bundled duplicate corpus."""

import re, sqlite3

STOP = set(
    "a an by how what should the every keep its with without through his her over my does after are may or about to if as can is at why from between in of one that did their below when on an has half do for and i during must a both get under on where at whole while it again same before all time use change last have two changing at than new know do so".split()
)
ALIASES = """digits rounding oracle decimal precision mpfr
lower upper enclosure quotient range bounds interval
remez minimax polynomial approximation error
matrix sparse linear solver convergence preconditioner
coarse grid correction residual restriction prolongation
constraints fitting infeasible optimization joint
orientation quaternion flips slerp rotation poses
geodesic latitude longitude date line sphere distance
gradient derivative backprop neural differentiation
spring oscillator integrator drift energy mechanics
heat flow pressure diffusion fluid fields
probability distribution mass earth mover matching cost
uncertainty confidence prior posterior calibration
tensor low rank factorization compression
frequency band border wavelet decomposition signal
random parallel deterministic seed repeat threads
overflow interpolation lerp cancellation stable finite
collinear determinant orientation triangle near zero predicates
contact stacks resting friction jitter solver crates
decimal reference regression tolerance floating exceptions
frame accumulator fixed simulation tick catchup steps
gamepad remap slot controller unplug disconnect reconnect
combat rollback hit duplicate fighting punch impact
platformer jump moving lift landing grounded feet
sweep fast wall collision tunneling body contact
enemy navigation obstacle closed door path patrol
tyre tire traction corner wheel vehicle grip
weapon aim cover line sight muzzle target camera
household needs person appliance contention reservation
routes passenger fare station traffic transit
room transition camera continuity stage viewport
survival local humans profiles player limit
bone mesh skin weights skeleton deformation
foot sliding inverse kinematics planted heel joint
motion matching locomotion trajectory search pose clip
loop expression facial markers trigger animation
mesh triangle topology normal inverted winding
prompt text generation reconstruction mesh views
terrain tile crack seam chunk procedural
stale decode cancel import asset project generation
license licence source permissions export rights attribution
atlas bleed neighbour texture pixels sprite
fence recycle buffer gpu busy lifetime
pitch texture upload width alignment row resize
refresh tearing display vsync latency pacing monitor
colour color gamut hdr sdr brightness tonemap washed
upscale temporal trails ghost particles jitter motion
reflection hair denoise noise history disocclusion
light emitter sampling ray path noise variance
budget memory gpu allocation pressure residency
amd wave lane partial kernel hip
backend vector simd batch avx rust tail scalar
playback seek frame decoder video timestamp
clip split trim cut timeline interval
shot footage edit relink movie source
video interpolation scene boundary hard cut ghost
speech voice lip subtitle rate dialogue sync
audio device clock unplug output reset backend
codec decode sample channel speaker layout flac
mix dialogue transient volume compressor loud peak
positional sound occlusion muffle door listener direction
audio sound replay drift clock sample cue sync impact timing
search retrieval relevant query offline knowledge index
remember learned observation restart failure history persistence
evaluate teacher answer quality grade benchmark
inference route cpu local fallback available model
provider api cloud remote response malformed
tool lesson list schema discovery mcp validation
weights checkpoint interrupted recover backup save
quantization precision int8 decision ranking model
reproduce experiment seed version evidence results
isolated external sandbox experiment scratch
editor drag undo redo history
selective asset scene copy edit reuse
project save recovery corruption restore backup
stream cache scene visible load cancel
hardware calibration driver gpu benchmark selection
mute accessibility captions sound visual cues
package deploy installer executable binary
test regression suite ctest missing skipped release""".splitlines()


def bucket(r):
    return "M%02d" % r["module_id"] if "module_id" in r else r["id"]


class Search:
    def __init__(self, rows, enhanced=True):
        self.db = sqlite3.connect(":memory:")
        self.db.execute(
            "CREATE VIRTUAL TABLE kb USING fts5(title,lesson,ck,terms,tokenize='porter unicode61')"
        )
        self.entries = {}
        self.enhanced = enhanced
        self.add(rows)

    def add(self, rows):
        staged = {}
        for r in rows:
            key = r["id"]
            prior = self.entries.get(key, staged.get(key))
            if prior is not None:
                if prior != r:
                    raise ValueError("Conflicting record " + key)
                continue
            staged[key] = dict(r)
        with self.db:
            for n, r in enumerate(staged.values(), len(self.entries) + 1):
                alias = (
                    ALIASES[r["module_id"] - 1]
                    if self.enhanced and "module_id" in r
                    else ""
                )
                self.db.execute(
                    "INSERT INTO kb(rowid,title,lesson,ck,terms) VALUES(?,?,?,?,?)",
                    (n, r["module"], r["lesson"], r["proposed_check"], alias),
                )
        self.entries.update(staged)
        self.rows = list(self.entries.values())
        return len(staged)

    def find(self, q):
        if type(q) != str or not q.strip() or len(q) > 256:
            raise ValueError("Expected 1 to 256 characters")
        tokens = [t for t in re.findall("[a-z0-9]+", q.lower()) if t not in STOP]
        if not tokens:
            return []
        query = " OR ".join('"' + t + '"' for t in tokens)
        matches = self.db.execute(
            "SELECT rowid FROM kb WHERE kb MATCH ? ORDER BY bm25(kb,3,2,1,2),rowid LIMIT 30",
            (query,),
        )
        best = {}
        for (idx,) in matches:
            r = self.rows[idx - 1]
            best.setdefault(bucket(r), r)
            if len(best) == 8:
                break
        return list(best.values())
