import asyncio, sys
from playwright.async_api import async_playwright
HOST = sys.argv[1] if len(sys.argv) > 1 else "10.99.0.2"
OUT = "/home/claude/halow-webcfg/tests/shots"
async def main():
    errs = []
    async with async_playwright() as p:
        b = await p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--no-sandbox"])
        ctx = await b.new_context(http_credentials={"username": "admin", "password": "admin"}, viewport={"width": 1100, "height": 900}, locale="fr-FR")
        pg = await ctx.new_page()
        pg.on("console", lambda m: errs.append(m.text) if m.type == "error" else None)
        pg.on("pageerror", lambda e: errs.append(str(e)))
        pg.on("dialog", lambda d: asyncio.ensure_future(d.accept()))
        await pg.goto(f"http://{HOST}/")
        await pg.wait_for_timeout(1500)
        await pg.screenshot(path=f"{OUT}/1_etat.png", full_page=True)
        for i, t in enumerate(["wl", "rf", "nw", "nd", "sy"], 2):
            await pg.click(f"nav a[data-t={t}]")
            await pg.wait_for_timeout(2200 if t == "nd" else 500)
            await pg.screenshot(path=f"{OUT}/{i}_{t}.png", full_page=True)
        # radio tab: out-of-band warning
        await pg.click("nav a[data-t=rf]")
        await pg.fill("#chan_list", "869.5")
        await pg.fill("#tx_power", "18")
        w1 = await pg.inner_text("#fwarn"); w2 = await pg.inner_text("#pwarn")
        print("freq warning:", w1); print("power warning:", w2)
        await pg.fill("#chan_list", "866.0, 867.0"); await pg.fill("#tx_power", "14")
        # save radio (bad key first)
        await pg.click("nav a[data-t=wl]")
        await pg.fill("#ssid", "CCPB-HaLow-Nord")
        await pg.fill("#key", "1234")
        await pg.click("text=Enregistrer et redémarrer >> nth=0")
        await pg.wait_for_timeout(500)
        print("toast(bad key):", await pg.inner_text("#toast"))
        await pg.click("text=Clé aléatoire")
        await pg.click("text=Enregistrer et redémarrer >> nth=0")
        await pg.wait_for_timeout(1500)
        print("overlay:", await pg.inner_text("#ovt"))
        await pg.screenshot(path=f"{OUT}/7_reboot.png")
        await b.close()
    print("JS errors:", errs or "none")
asyncio.run(main())
