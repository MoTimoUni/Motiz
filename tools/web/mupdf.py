"""MuPDF für den Browser bauen: nur PDF, mit Threads. Zwei Durchgänge, weil Qt eigene Kopien von
FreeType, libjpeg und zlib mitbringt: Doppelte Namen bekommen beim zweiten Mal ein Vorwort.
Aufruf aus Git Bash: source umgebung.sh; "$EMSDK_PYTHON" mupdf.py"""
import glob, os, re, subprocess, sys
W = os.environ["MOTIZ_WEB"]; SRC = W + "/laden/mupdf/mupdf-1.28.7-source"; EM = W + "/werkzeuge/emsdk/upstream"
PY = sys.executable.replace("\\", "/"); NINJA = "C:/msys64/ucrt64/bin/ninja.exe"
os.chdir(SRC)
v = {}
for z in open("Makelists", encoding="utf-8"):
    if m := re.match(r"(\w+)\s*\+?=\s*(.*)", z.strip()): v.setdefault(m[1], []).append(m[2])
AUS = "XPS SVG CBZ IMG HTML MD FB2 MOBI EPUB OFFICE TXT HTML_ENGINE OCR_OUTPUT DOCX_OUTPUT ODT_OUTPUT JS BARCODE BROTLI HYPHEN HYPHEN_ALL ICC".split()
BASIS = ("-O2 -DNDEBUG -pthread -msimd128 -w -Iinclude -DHAVE_PTHREAD "
         + " ".join(f"-DFZ_ENABLE_{a}=0" for a in AUS)
         + " -DTOFU -DTOFU_CJK_EXT -DTOFU_CJK_LANG -DTOFU_EMOJI -DTOFU_HISTORIC -DTOFU_SYMBOL -DTOFU_SIL")
FREMD = "FREETYPE LIBJPEG ZLIB JBIG2DEC OPENJPEG".split()
ALLE = " ".join(" ".join(v.get(l + "_CFLAGS", [])) for l in FREMD + ["LCMS2", "MUJS", "GUMBO", "HARFBUZZ", "BROTLI", "CMARKGFM", "EXTRACT"])

def schrift(p):
    n = re.sub(r"[.-]", "_", os.path.basename(p)); z = f"generated/{p}.c"
    if not os.path.exists(z):
        os.makedirs(os.path.dirname(z), exist_ok=True); d = open(p, "rb").read()
        with open(z, "w") as f:
            f.write(f"const unsigned char _binary_{n}[] =\n")
            f.writelines('"' + "".join(f"\\x{b:02x}" for b in d[i:i + 16]) + '"\n' for i in range(0, len(d), 16))
            f.write(f";\nconst unsigned int _binary_{n}_size = sizeof(_binary_{n}) - 1;\n")
    return z

def bauen(ziel, extra):
    os.makedirs(ziel, exist_ok=True); q = []
    for l in FREMD:
        fl = " ".join(v.get(l + "_CFLAGS", []) + v.get(l + "_BUILD_CFLAGS", []))
        q += [(s, fl, "fremd") for s in v[l + "_SRC"]]
    for d in ("fitz", "pdf", "reflow", "cbz", "xps", "svg", "html"): q += [(s.replace("\\", "/"), ALLE, "mupdf") for s in sorted(glob.glob(f"source/{d}/*.c"))]
    for s in sorted(glob.glob("resources/fonts/urw/*.cff")) + ["resources/fonts/droid/DroidSansFallback.ttf"]: q.append((schrift(s.replace("\\", "/")), "-O0", "mupdf"))
    esc = lambda s: s.replace("$", "$$").replace(":", "$:")
    with open(ziel + "/build.ninja", "w") as f:
        f.write(f"rule cc\n  command = {PY} -E {EM}/emscripten/emcc.py {BASIS} {extra} $fl -MMD -MF $out.d -c $in -o $out\n  depfile = $out.d\n  deps = gcc\n"
                f"rule ar\n  command = cmd /c del /q $delout 2>nul & {PY} -E {EM}/emscripten/emar.py rcs $out @$out.rsp\n  rspfile = $out.rsp\n  rspfile_content = $in\n")
        teile = {"fremd": [], "mupdf": []}
        for s, fl, t in q:
            o = f"{ziel}/{s}.o"; teile[t].append(o); f.write(f"build {esc(o)}: cc {s}\n  fl = {fl}\n")
        for t, os_ in teile.items():
            a = f"{ziel}/lib{t}.a"; f.write(f"build {esc(a)}: ar {' '.join(map(esc, os_))}\n  delout = {a.replace('/', chr(92))}\n")
    subprocess.run([NINJA, "-f", ziel + "/build.ninja", "-j12", "--quiet"], check=True)

def namen(lib):
    o = subprocess.run([EM + "/bin/llvm-nm.exe", "--defined-only", "--extern-only", "-j", lib], capture_output=True, text=True).stdout
    return {z.strip() for z in o.splitlines() if re.fullmatch(r"[A-Za-z_]\w*", z.strip())}

# FreeType hebt diesen einen Namen selbst wieder auf, dort das Vorwort nachtragen
p = "thirdparty/freetype/src/base/ftcalc.c"; t = open(p, encoding="utf-8").read()
if "mu_FT_MulFix" not in t:
    assert t.count("#  undef FT_MulFix\n#endif\n") == 1
    open(p, "w", encoding="utf-8", newline="\n").write(t.replace("#  undef FT_MulFix\n#endif\n", "#  undef FT_MulFix\n#endif\n#ifdef FT_Activate_Size\n#define FT_MulFix mu_FT_MulFix\n#endif\n"))
EINS, ZWEI = W + "/bau/mupdf1", W + "/bau/mupdf"
bauen(EINS, "")
qt = set().union(*(namen(p) for p in glob.glob(W + "/werkzeuge/qt/lib/*.a") + glob.glob(W + "/werkzeuge/qt/plugins/*/*.a")))
eigen = namen(EINS + "/libfremd.a") | namen(EINS + "/libmupdf.a")
doppelt = sorted(eigen & qt); print("doppelt mit Qt:", len(doppelt), doppelt[:6])
os.makedirs(ZWEI, exist_ok=True); h = ZWEI + "/umbenennen.h"; t = "#pragma once\n" + "".join(f"#define {n} mu_{n}\n" for n in doppelt)
if not os.path.exists(h) or open(h).read() != t: open(h, "w").write(t)
bauen(ZWEI, f"-include {h}")
rest = sorted((namen(ZWEI + "/libfremd.a") | namen(ZWEI + "/libmupdf.a")) & qt); print("danach noch doppelt:", rest)
