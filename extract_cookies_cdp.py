import json
import sys
import urllib.request

import websocket

OUT = r"E:\Projects\youtube-downloader\cookies.txt"
URLS = ["https://www.youtube.com/", "https://google.com/"]


def main():
    targets = json.load(urllib.request.urlopen("http://127.0.0.1:9222/json/list"))
    page = next((t for t in targets if t.get("type") == "page"), None)
    if page is None:
        browser = json.load(urllib.request.urlopen("http://127.0.0.1:9222/json/version"))
        ws = websocket.create_connection(browser["webSocketDebuggerUrl"])
        ws.send(json.dumps({"id": 1, "method": "Target.createTarget",
                            "params": {"url": "https://www.youtube.com/"}}))
        ws.recv()
        import time
        time.sleep(5)
        targets = json.load(urllib.request.urlopen("http://127.0.0.1:9222/json/list"))
        page = next(t for t in targets if t.get("type") == "page")
        ws.close()

    ws = websocket.create_connection(page["webSocketDebuggerUrl"])
    ws.send(json.dumps({"id": 1, "method": "Network.getCookies",
                        "params": {"urls": URLS}}))
    while True:
        msg = json.loads(ws.recv())
        if msg.get("id") == 1:
            break
    ws.close()

    if "error" in msg:
        sys.exit(f"CDP error: {msg['error']}")

    cookies = msg["result"]["cookies"]
    with open(OUT, "w", encoding="utf-8") as f:
        f.write("# Netscape HTTP Cookie File\n")
        f.write("# https://curl.haxx.se/rfc/cookie_spec.html\n")
        f.write("# This is a generated file! Do not edit.\n\n")
        for c in cookies:
            domain = c["domain"]
            include_sub = "TRUE" if domain.startswith(".") else "FALSE"
            path = c["path"]
            secure = "TRUE" if c["secure"] else "FALSE"
            expiry = int(c.get("expires", 0) or 0)
            f.write(f"{domain}\t{include_sub}\t{path}\t{secure}\t"
                    f"{expiry}\t{c['name']}\t{c['value']}\n")

    yt = sum(1 for c in cookies if "youtube.com" in c["domain"])
    auth = [c["name"] for c in cookies if c["name"] in
            ("SAPISID", "LOGIN_INFO", "SID", "__Secure-1PSID", "SIDCC")]
    print(f"total cookies: {len(cookies)}, youtube.com: {yt}")
    print(f"auth cookies present: {auth}")


if __name__ == "__main__":
    main()