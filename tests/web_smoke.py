"""Exercise actual static assets against a simulated device API in Chromium."""
from pathlib import Path
from playwright.sync_api import sync_playwright
import json, shutil, os

assets = Path(__file__).resolve().parents[1] / "sd/www"
rec = dict(title="BBC Shipping Forecast", date="6 Nov", bytes=9437184, durationMs=730000, available=True)
status = dict(current=rec, backup=rec, mode="Idle", hours=3, brightness=96,
              timezone="CET-1CEST,M3.5.0/2,M10.5.0/3", feed="https://example.org/feed")
received = []
offline = False

def handle(route):
    path = route.request.url.split("device.test")[-1]
    if path == "/api/status":
        if offline:
            return route.abort()
        return route.fulfill(json=status)
    if path.startswith("/api/"):
        received.append((path,route.request.post_data_json,route.request.headers.get("x-device-key")))
        return route.fulfill(status=202, body="Request accepted.")
    f = assets / (path.lstrip("/") or "index.html")
    route.fulfill(path=f)

with sync_playwright() as p:
    browser = p.chromium.launch(executable_path=os.environ.get("CHROMIUM_EXECUTABLE") or shutil.which("chromium"),args=["--no-sandbox"])
    page = browser.new_page(viewport={"width":390,"height":844})
    page.route("http://device.test/**", handle)
    page.goto("http://device.test/")
    page.wait_for_selector("#currentTitle:text('BBC Shipping Forecast')")
    assert "12:10" in page.locator("#currentMeta").inner_text()
    page.click("[data-action=play]")
    page.fill("#key","test-key")
    page.click("button[value=ok]")
    page.wait_for_selector("#message:text('accepted')")
    assert received[-1]==("/api/action",{"action":"play"},"test-key")
    offline=True
    page.wait_for_selector("#connection:text('Waiting for player')",timeout=9000)
    offline=False
    page.wait_for_selector("#message:text('Connected to the player')",timeout=9000)
    page.click("a[href='#areas']")
    assert page.locator("#areas img").evaluate("e=>e.decode().then(()=>e.naturalWidth)") == 1500
    page.click("a[href='#settings']")
    page.fill("[name=hours]","6")
    page.click("#preferences button")
    assert received[-1][1]["hours"] == 6 and "password" not in received[-1][1]
    page.click("a[href='#diagnostics']")
    assert page.locator("#stats dt").count()>0
    assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
    browser.close()
print("PASS mobile web: status, metadata, key prompt, play request, disconnect/reconnect, PNG, settings, diagnostics, width")
