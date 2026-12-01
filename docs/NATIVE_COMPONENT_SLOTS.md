# Native component slots (experimental)
A component may declare one `slot {}` in its body and callers may supply children with a trailing block.
```noqeri
component Card(title: string) {
    article { h2 { title } slot {} }
}
route "/" {
    Card("Account") { p { "Caller-provided content" } }
}
```
The slot retains lexical bindings from the caller. Empty slots render nothing. Calls with children but no declared slot fail closed, and duplicate slot declarations are rejected when called. Existing no-child components remain supported. The static, server and build-client emitters are updated; native compilation and server-action/client behavior require verification before merging.
