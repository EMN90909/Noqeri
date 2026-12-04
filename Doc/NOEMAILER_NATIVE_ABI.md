# Native NoeMailer ABI

The portable C backend recognizes the exact native package networking and SMTP
submission symbols. Build to an object with `noqeri build source.noqeri output.o --backend=c`
then link the package archive and OpenSSL with the host linker. The direct
`build-exe --backend=c` route does not yet resolve third-party package libraries.
Unknown externs are still rejected. This is a typed, opt-in package ABI, not
an embedded SMTP server or a claim that all Noqeri pointer/slice lowering is qualified.

The typed registry also supports opaque pool open/send/close handles, with LOGIN and XOAUTH2 selected by the package configuration. The caller owns the handle and must stop concurrent callers before closing it. No automatic external archive resolution is claimed.
