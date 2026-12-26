"""Rebuild website.html using the portal's real stylesheet."""
from pathlib import Path

HERE = Path(__file__).resolve().parent
css = (HERE.parents[2] / "homelab/portal/static/portal.css").read_text(encoding="utf-8")
# Scope page-level rules so the mockups can sit inside another page.
css = css.replace(":root{", ".site{", 1).replace("body{", ".site{", 1)
source = (HERE / "website.src.html").read_text(encoding="utf-8")
(HERE / "website.html").write_text(source.replace("/*PORTAL_CSS*/", css), encoding="utf-8")
