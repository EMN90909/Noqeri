# Declarative native controls

Native static build and serve-app support browser-managed HTML dialog commands,
popovers, datalists, meters and progress elements. These need no browser script.
Use unique, app-provided target IDs. The browser must support the corresponding
HTML feature; offer a disclosure or separate page fallback for older clients.
The compiler does not accept arbitrary event-handler attributes, custom
commands or inline styles. contenteditable is local browser editing, not a
form submission or storage mechanism. The legacy build-client emitter
intentionally rejects the new declarative command and popover attributes.
