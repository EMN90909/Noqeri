#!/usr/bin/env python3
"""Run with python3 tests/native_web_soft.py path/to/noqeri-web."""
import pathlib, subprocess, sys, tempfile
compiler = str(pathlib.Path(sys.argv[1]).resolve())
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    source = root / "source"
    source.mkdir()
    (source / "main.noqeri").write_text('route "/" { main { a href: "/about" { "About" } } }\nroute "/about" { main { h1 { "About" } } }\n')
    for mode in ("build", "build-soft"):
        dest = root / mode
        subprocess.run([compiler, mode, str(source), str(dest)], check=True)
        html = (dest / "index.html").read_text()
        about = (dest / "about/index.html").read_text()
        assert "@view-transition" in (dest / "theme.css").read_text()
        if mode == "build":
            assert "<script" not in html and "<script" not in about
            assert not (dest / "__nq/navigation.js").exists()
        else:
            assert '/__nq/navigation.js' in html and '/__nq/navigation.js' in about
            assert 'href="/theme.css"' in about
            assert 'script-src' in html and (dest / "__nq/navigation.js").is_file()
print("static mode output checks passed")
