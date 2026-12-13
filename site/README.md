# Noqeri compiler repository landing page

The authoritative native source is `main.noqeri`. The native compiler produces ordinary HTML and CSS with no browser JavaScript, Node.js or framework dependency. The existing `index.html` and `landing.css` are a matching static fallback for hosts already serving this directory; keep them synchronized with the native source.

Build and preview:

```sh
cmake -S . -B build
cmake --build build --target noqeri-web
bash site/build.sh
python3 -m http.server 8080 --directory dist/noqeri-site
```

The optional build wrapper copies the existing brand assets and sets document metadata (the native compiler currently emits a fixed title). Publish `dist/noqeri-site` on a static host. For a different compiler path, set `NOQERI_WEB`. An output directory may be passed as the first argument.

The separate Noqeriweb project is not modified. Noqeri Labs is not present in the existing compiler-repository landing page. Example output is illustrative, not a live interpreter.
