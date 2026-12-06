#!/usr/bin/env python3
"""Qualify web/application frontend targets and CSS document navigation."""
from pathlib import Path
import subprocess
import tempfile

web = Path(__import__("sys").argv[1]).resolve()
source = '''
frontend application
navigation {
    transitions: true
    prefetch: true
    duration: 280
    ease: "out"
}
theme { primary: "#2457d6" }
route "/" {
    main class: "page" {
        h1 { "Home" }
        a href: "/about" { "About" }
    }
}
route "/about" {
    main class: "page" { h1 { "About" } }
}
'''

with tempfile.TemporaryDirectory(prefix="noqeri-frontends-") as folder:
    root = Path(folder)
    (root / "main.noqeri").write_text(source)
    web_dist = Path(str(root) + "-web")
    app_dist = Path(str(root) + "-app")
    for command, output in (("build", web_dist), ("build-app", app_dist)):
        result = subprocess.run([str(web), command, str(root), str(output)],
                                capture_output=True, text=True, timeout=30)
        assert result.returncode == 0, (command, result.stdout, result.stderr)
    css = (web_dist / "theme.css").read_text()
    html = (web_dist / "index.html").read_text()
    assert "@view-transition { navigation: auto; }" in css
    assert "::view-transition-old(root)" in css
    assert 'rel="prefetch"' in html and 'href="/about"' in html
    assert "<script" not in html.lower()
    manifest = (app_dist / "noqeri-application.json").read_text()
    assert '"frontend": "application"' in manifest
    assert '"javascript_required": false' in manifest
print("PASS: web/application frontends, CSS document transitions and no-JS prefetch hints")
