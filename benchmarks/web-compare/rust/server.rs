use std::io::{Read, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::{Arc, Mutex};
use std::thread;

struct State {
    last: String,
    count: u64,
}

fn handle(mut stream: TcpStream, state: Arc<Mutex<State>>) {
    let mut buf = [0u8; 8192];
    let n = match stream.read(&mut buf) {
        Ok(n) if n > 0 => n,
        _ => return,
    };
    let req = String::from_utf8_lossy(&buf[..n]);
    let first_line = req.lines().next().unwrap_or("");
    let mut parts = first_line.split_whitespace();
    let method = parts.next().unwrap_or("GET");
    let path = parts.next().unwrap_or("/");

    let (status, body) = if path == "/hello" {
        ("200 OK", "<p>hello</p>".to_string())
    } else if let Some(x) = path.strip_prefix("/echo/") {
        ("200 OK", format!("<p>{}</p>", x))
    } else if path == "/read" {
        let s = state.lock().unwrap();
        ("200 OK", format!("<p>{}:{}</p>", s.last, s.count))
    } else if path == "/write" && method == "POST" {
        let body_part = req.split("\r\n\r\n").nth(1).unwrap_or("");
        let val = body_part
            .split('&')
            .find_map(|kv| kv.strip_prefix("v="))
            .unwrap_or("bench");
        let mut s = state.lock().unwrap();
        s.last = val.to_string();
        s.count += 1;
        ("200 OK", "ok".to_string())
    } else {
        ("404 Not Found", "nf".to_string())
    };

    let resp = format!(
        "HTTP/1.1 {}\r\nContent-Type: text/html\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}",
        status,
        body.len(),
        body
    );
    let _ = stream.write_all(resp.as_bytes());
}

fn main() {
    let port = std::env::args().nth(1).unwrap_or_else(|| "4000".to_string());
    let listener = TcpListener::bind(format!("127.0.0.1:{}", port)).unwrap();
    let state = Arc::new(Mutex::new(State {
        last: "none".to_string(),
        count: 0,
    }));
    for stream in listener.incoming() {
        if let Ok(s) = stream {
            let st = Arc::clone(&state);
            thread::spawn(move || handle(s, st));
        }
    }
}
