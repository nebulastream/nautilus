// Renders each <section> of diagrams.html to img/<id>.png (2x).
// Optional arguments name the sections to render; default is all of them.
const { chromium } = require('playwright');
const path = require('path');
(async () => {
  const b = await chromium.launch();
  const p = await b.newPage({ viewport: { width: 1350, height: 600 }, deviceScaleFactor: 2 });
  await p.goto('file://' + path.resolve(__dirname, 'diagrams.html'));
  await p.evaluate(() => document.fonts.ready);
  const only = process.argv.slice(2);
  for (const id of await p.$$eval('section', s => s.map(x => x.id))) {
    if (only.length && !only.includes(id)) continue;
    await p.locator('#' + id).screenshot({ path: path.join(__dirname, 'img', id + '.png') });
    console.log(id);
  }
  await b.close();
})();
