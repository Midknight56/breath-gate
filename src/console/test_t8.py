import sys
from urllib.error import HTTPError
from urllib.request import Request, urlopen

from playwright.sync_api import expect, sync_playwright


def check(base):
    with sync_playwright() as browser_driver:
        browser = browser_driver.chromium.launch(headless=True)
        page = browser.new_page(viewport={"width": 390, "height": 844})
        page.set_default_timeout(10000)
        errors = []
        page.on("pageerror", lambda error: errors.append(str(error)))
        assert page.goto(base).ok
        expect(page.get_by_role("heading", name="Therapist")).to_be_visible()
        expect(page.get_by_text("research prototype, not a medical device", exact=True)).to_be_visible()
        expect(page.locator("#window")).to_have_text("−3 to 3 mm")
        expect(page.locator("#lamp")).to_have_text("Beam OFF")
        expect(page.locator("#reason")).to_have_text("Stale sample")
        expect(page.locator("#samples")).to_have_text("0")
        trace = page.get_by_role("img", name="Beam transition trace")
        expect(trace).to_be_visible()
        print("PASS therapist window, empty trace and initial hold", flush=True)

        expect(page.locator("#lamp")).to_have_text("Beam ON", timeout=25000)
        expect(page.locator("#reason")).to_have_text("None")
        expect(page.locator("#samples")).not_to_have_text("0")
        expect(page.locator("#samples")).to_have_text(sys.argv[2], timeout=25000)
        expect(page.locator("#lamp")).to_have_text("Beam OFF")
        expect(page.locator("#reason")).to_have_text("Stale sample")
        expect(page.locator("#trace-summary")).to_contain_text("2 transitions")
        assert trace.evaluate("(canvas) => canvas.getContext('2d').getImageData(0, 0, canvas.width, canvas.height).data.some((value, i) => i % 4 === 3 && value > 0)")
        print("PASS guest state changes, sample progress and journal trace", flush=True)

        page.get_by_role("link", name="Physicist").click()
        expect(page.get_by_role("heading", name="Physicist")).to_be_visible()
        expect(page.locator("#mode")).to_have_text("Amplitude")
        expect(page.locator("#window")).to_have_text("−3 to 3 mm")
        expect(page.locator("#samples")).to_have_text(sys.argv[2])
        page.get_by_role("link", name="Timing report").click()
        expect(page.get_by_role("heading", name="Timing report")).to_be_visible()
        report = page.frame_locator("#report")
        expect(report.get_by_role("heading", name="Controller timing test fixture")).to_be_visible()
        expect(report.get_by_text("100 ms reference")).to_be_visible()
        assert not errors, errors
        print("PASS physicist setup and timing report page with fixture", flush=True)

        for path, method, status in [("/state", "POST", 405), ("/gate-journal.csv", "GET", 404)]:
            try:
                urlopen(Request(base + path, method=method), timeout=5).close()
            except HTTPError as error:
                assert error.code == status, (path, error.code)
            else:
                raise AssertionError(f"{method} {path} should return {status}")
        print("PASS page server accepts reads on named routes only", flush=True)

        page.get_by_role("link", name="Therapist").click()
        expect(page.locator("#lamp")).to_have_text("Beam unknown", timeout=20000)
        expect(page.locator("#reason")).to_have_text("Waiting for controller state")
        expect(page.locator("#samples")).to_have_text("Unavailable")
        assert not errors, errors
        print("PASS controller disconnect clears live values", flush=True)


if __name__ == "__main__":
    check(sys.argv[1])
