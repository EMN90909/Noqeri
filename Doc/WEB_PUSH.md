# Noqeri Web Push

Noqeri Web Push is an opt-in browser capability for view projects. It lowers to the standard browser Push API and a generated same-origin service worker; it does not use WebSockets or polling for delivery.

## Browser and deployment requirements

- Serve the application over HTTPS. http://localhost is allowed for local development.
- The browser must support Notifications, Service Workers, and PushManager.
- Permission is never requested during initial page load. Call notify.request() from a user gesture such as a button click.
- Expose only a VAPID public key at build time with NOQERI_WEB_PUSH_PUBLIC_KEY. Never place a VAPID private key in a project or generated browser asset.

## Example

    view {
      button on.click {
        notify.request()
      } {
        "Enable notifications"
      }

      button on.click {
        notify.subscribe()
      } {
        "Subscribe this browser"
      }
    }

The compiler recognizes the notify.* capability and emits a noqeri-push-sw.js service worker only for projects that use it. The generated runtime supports:

- notify.supported()
- notify.permission()
- notify.request()
- notify.register()
- notify.subscribe()
- notify.unsubscribe()
- notify.subscription()
- notify.enabled()
- notify.state()
- notify.send("/api/push-subscriptions")

notify.subscribe() requires permission to already be granted; this prevents a silent permission prompt. notify.send() posts only the validated PushSubscription fields to a same-origin backend endpoint:

    {
      "endpoint": "https://push-service.example/subscription",
      "expirationTime": null,
      "keys": { "p256dh": "...", "auth": "..." }
    }

## Service-worker behavior

The generated worker listens for push, safely parses JSON or text payloads, and supports title, body, icon, badge, image, data, and url. Notification clicks focus an existing same-origin application window when possible, otherwise they open the validated same-origin URL. Malformed payloads fall back to a safe default notification and never execute payload content.

Subscription failures, expiration, unsupported browsers, insecure origins, and non-2xx backend responses are surfaced as errors to the application. The application should remove invalid subscriptions when its push provider returns an invalid-subscription response and may call notify.subscription() again after a service-worker update.

## Security

Noqeri rejects cross-origin subscription endpoints, unsafe backend paths, and malformed subscription structures. Browser code contains no private VAPID credential and the worker treats payload values as data only. The application backend remains responsible for authenticating the subscriber, authorizing notification topics, storing subscriptions securely, and sending signed Web Push requests.

## Build

    NOQERI_WEB_PUSH_PUBLIC_KEY="$VAPID_PUBLIC_KEY" node Runtime/web-project.mjs examples/web_push dist
    node --test tests/web-views.test.mjs

The output includes noqeri-push-sw.js at the project root and marks web_push: true in __noqeri/manifest.json.
