// Lädt Motiz: holt vorher die Notizen aus dem Speicher des Browsers.
const de = (navigator.language || 'de').startsWith('de');
const t = (a, b) => de ? a : b;
const text = document.querySelector('#text'), balken = document.querySelector('#balken'), laden = document.querySelector('#laden');
const HEIM = '/home/web_user';

function ende(nachricht) {
  document.querySelector('#flaeche').style.visibility = 'hidden';
  laden.style.display = 'flex';
  balken.remove();
  text.textContent = nachricht;
}

// Ein Programmteil in Stücken laden, damit der Balken sich bewegt
async function holen(adresse, groesse, weiter) {
  const r = await fetch(adresse);
  if (!r.ok) throw new Error(adresse + ': ' + r.status);
  const teile = [];
  let n = 0;
  for (const leser = r.body.getReader(); ;) {
    const { done, value } = await leser.read();
    if (done) break;
    teile.push(value);
    n += value.length;
    weiter(Math.min(n / groesse, 1));
  }
  return new Blob(teile, { type: r.headers.get('Content-Type') });
}

// Ein Stift liefert mehr Punkte, als der Bildschirm Bilder zeigt. Der Browser bündelt sie, und Qt nähme nur den
// letzten: Schnelle Schrift würde eckig. Deshalb jeden Punkt einzeln weitergeben.
addEventListener('pointermove', e => {
  if (!e.isTrusted || e.pointerType !== 'pen' || !e.buttons) return;
  const punkte = e.getCoalescedEvents?.() ?? [];
  if (punkte.length < 2) return;
  const ziel = e.composedPath()[0];
  e.stopImmediatePropagation();
  for (const p of punkte)
    ziel.dispatchEvent(new PointerEvent('pointermove', {
      bubbles: true, cancelable: true, composed: true, view: window, pointerId: e.pointerId, pointerType: 'pen', isPrimary: e.isPrimary,
      button: e.button, buttons: e.buttons, clientX: p.clientX, clientY: p.clientY, screenX: p.screenX, screenY: p.screenY,
      pressure: p.pressure, tangentialPressure: p.tangentialPressure, tiltX: p.tiltX, tiltY: p.tiltY, twist: p.twist, width: p.width, height: p.height,
      ctrlKey: e.ctrlKey, shiftKey: e.shiftKey, altKey: e.altKey, metaKey: e.metaKey,
    }));
}, true);

// Qt gibt dem Browser für jedes Bild das ganze Fenster, auch wenn nur ein kurzer Strich dazukommt. Auf dem Surface
// sind das über 20 MB, und Firefox braucht dafür selbst auf einem schnellen PC 15 ms. Deshalb merken wir uns, welche
// Zeilen Qt wirklich erneuert hat, und geben nur die weiter. (Über WebGL war Schreiben schneller, Rollen langsamer.)
const holeFlaeche = HTMLCanvasElement.prototype.getContext;
HTMLCanvasElement.prototype.getContext = function (art, ...rest) {
  const flaeche = holeFlaeche.call(this, art, ...rest);
  if (art !== '2d' || !flaeche || !this.classList.contains('qt-window-canvas')) return flaeche;
  // Eine neue Größe leert die Fläche: danach einmal alles
  let leer = true;
  for (const mass of ['width', 'height']) {
    const { get, set } = Object.getOwnPropertyDescriptor(HTMLCanvasElement.prototype, mass);
    Object.defineProperty(this, mass, { configurable: true, get, set(wert) { leer = true; set.call(this, wert); } });
  }
  return {
    createImageData(b, h) {
      const bild = flaeche.createImageData(b, h), teile = [];
      return {
        data: {
          // Qt ruft das auf mit einem Block aus ganzen Zeilen oder mit einem Stück einer einzelnen Zeile
          set(punkte, ab) {
            bild.data.set(punkte, ab);
            const p = ab / 4, x = p % b, y = (p - x) / b, n = punkte.length / 4, t = teile[teile.length - 1];
            const breit = Math.min(n, b), hoch = Math.ceil(n / b);
            if (t && t.x === x && t.b === breit && t.y + t.h === y) t.h += hoch;
            else teile.push({ x, y, b: breit, h: hoch });
          },
        },
        zeigen() {
          if (leer) flaeche.putImageData(bild, 0, 0);
          else for (const t of teile) flaeche.putImageData(bild, 0, 0, t.x, t.y, t.b, t.h);
          leer = false;
          teile.length = 0;
        },
      };
    },
    putImageData: bild => bild.zeigen(),
  };
};

async function los() {
  text.textContent = t('Motiz wird geladen …', 'Loading Motiz …');
  if (!crossOriginIsolated || typeof SharedArrayBuffer === 'undefined')
    return ende(t('Dieser Browser kann Motiz nicht ausführen. Es klappt mit einem aktuellen Chrome, Edge, Firefox oder Safari.',
                  'This browser can’t run Motiz. It works with a current version of Chrome, Edge, Firefox or Safari.'));
  // Zwei Tabs mit denselben Notizen würden sich gegenseitig überschreiben: Nur einer arbeitet, der andere wartet
  const bleiben = () => new Promise(() => {});
  if (!await new Promise(ja => navigator.locks.request('motiz', { ifAvailable: true }, s => { ja(!!s); return s ? bleiben() : null; }))) {
    balken.style.visibility = 'hidden';
    text.textContent = t('Motiz ist schon in einem anderen Tab offen. Sobald du ihn schließt, geht es hier weiter.',
                         'Motiz is already open in another tab. As soon as you close it, you can carry on here.');
    await new Promise(ja => navigator.locks.request('motiz', () => { ja(); return bleiben(); }));
    balken.style.visibility = 'visible';
    text.textContent = t('Motiz wird geladen …', 'Loading Motiz …');
  }
  const teile = window.motizTeile, summe = Object.values(teile).reduce((a, b) => a + b, 0), stand = {};
  const blobs = Object.fromEntries(await Promise.all(Object.entries(teile).map(async ([name, groesse]) =>
    [name, await holen(name + '?' + window.motizFassung, groesse, x => {
      stand[name] = x * groesse;
      balken.value = Object.values(stand).reduce((a, b) => a + b, 0) / summe;
    })])));
  const module = await WebAssembly.compile(await blobs['motiz.wasm'].arrayBuffer());
  const daten = URL.createObjectURL(blobs['motiz.data']);
  const instanz = await qtLoad({
    locateFile: name => name === 'motiz.data' ? daten : name,
    preRun: [m => {
      // Alles im persönlichen Ordner bleibt im Browser liegen, geschrieben wird von selbst
      m.FS.mkdirTree(HEIM);
      const platz = m.FS.mount(m.IDBFS, { autoPersist: true }, HEIM).mount, sichern = m.IDBFS.syncfs;
      let fehler = 0;
      m.IDBFS.syncfs = (mount, holen, fertig) => sichern(mount, holen, e => {
        fertig(e);
        if (holen) return;
        // Wurde eine Datei während des Sicherns umbenannt (44: gibt es nicht), klappt es beim nächsten Mal.
        // Alles andere bekommt der Nutzer gesagt.
        const vorher = fehler;
        fehler = e ? fehler + (e.errno === 44 ? .2 : 1) : 0;
        if (!e) return;
        if (e.errno !== 44) console.warn(e);
        if (vorher < 3 && fehler >= 3) m._motiz_store_failed();
        setTimeout(() => m.IDBFS.queuePersist(mount), fehler < 3 ? 300 : 10000);
      });
      m.motizUngesichert = () => fehler > 0 || !!platz.idbPersistState;
      m.addRunDependency('notizen');
      m.FS.syncfs(true, e => {
        // Ohne die alten Notizen nicht anfangen: Das nächste Sichern würde sie löschen
        if (e) {
          console.error(e);
          return ende(t('Motiz kommt nicht an deine Notizen in diesem Browser. Bitte lade die Seite neu. Im privaten Modus klappt es nicht.',
                        'Motiz can’t reach your notes in this browser. Please reload the page. It doesn’t work in private mode.'));
        }
        m.removeRunDependency('notizen');
      });
    }],
    qt: {
      entryFunction: motizLaden,
      module: Promise.resolve(module),
      containerElements: [document.querySelector('#flaeche')],
      onLoaded: () => {
        laden.style.display = 'none';
        document.querySelector('#flaeche').style.visibility = 'visible';
      },
      onExit: e => {
        console.error(e);
        ende(t('Motiz ist leider abgestürzt. Bitte lade die Seite neu, deine Notizen sind noch da.',
               'Sorry, Motiz has crashed. Please reload the page, your notes are still there.'));
      },
    },
  });
  window.motiz = instanz;
}
los().catch(e => {
  console.error(e);
  ende(t('Motiz konnte nicht geladen werden. Bitte lade die Seite neu.', 'Motiz couldn’t be loaded. Please reload the page.'));
});
