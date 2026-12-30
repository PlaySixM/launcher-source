'use strict';
// The page's texts (app.js "texts"): English is complete, a language covers whole surfaces, C++ sentences are still the ones sent.
const assert = require('node:assert/strict');
const vm = require('node:vm');
const read = (name) => require('node:fs').readFileSync(require.resolve('../' + name), 'utf8').replace(/\r\n/g, '\n')
  .replace(/" SERVICE_(AUTH|SITE|CHAT)_NAME "/g, (_, name) => '%' + name.toLowerCase() + '%'); // service.hpp: the page's texts have the same names
const src = read('launcher_ui/app.js');
const block = src.slice(src.indexOf('// ---- texts ---'), src.indexOf('// ---- end of texts ---'));
assert(block.length > 1000);
const { TEXT, LANGUAGES, LANGUAGE_READY, tr } = vm.runInNewContext(block + '\n({ TEXT, LANGUAGES, LANGUAGE_READY, tr })');
const slots = (t) => (t.match(/\{\w+\}/g) || []).sort().join();
const surface = (id) => id.split('.')[0];
const english = Object.keys(TEXT.en);

// Every language: known ids, the same values, and a surface completely or not at all.
assert.deepEqual(Object.keys(TEXT).sort(), Array.from(LANGUAGES, ([id]) => id).sort());
for (const [language, texts] of Object.entries(TEXT)) {
  const covered = new Set(Object.keys(texts).map(surface));
  for (const [id, text] of Object.entries(texts)) {
    assert(id in TEXT.en, language + ' ' + id + ' has an English text');
    assert(text.trim(), id);
    assert.equal(slots(text), slots(TEXT.en[id]), language + ' ' + id + ' joins the same values');
  }
  for (const id of english) if (covered.has(surface(id))) assert(id in texts, language + ' has part of "' + surface(id) + '" but not ' + id);
}
assert.deepEqual([...new Set(Object.keys(TEXT.es).map(surface))], [...new Set(english.map(surface))]);
if (LANGUAGE_READY) for (const [language, texts] of Object.entries(TEXT)) for (const id of english) assert(id in texts, language + ' is offered, so it needs ' + id);

// Every id the page asks for exists, and every id is used.
const code = src.replace(block, '');
for (const [, id] of code.matchAll(/\btr(?:\.nodes)?\('([\w.]+)'[,)]/g)) assert(id in TEXT.en, id);
for (const [, id] of code.matchAll(/\btr\.count\('([\w.]+)'[,)]/g)) assert(id + '.one' in TEXT.en && id + '.many' in TEXT.en, id);
const built = [/^stream\.(sound|texture|model)\./, /^play\.state\./, /^setup\.gpu\./, /\.said\./, /^error\.SIXM-/, /^nav\./, /^update\.trouble\./];
for (const [, page, title, label] of read('launcher_ui/index.html').matchAll(/<button data-page="(\w+)"[^>]* title="([^"]+)"[^>]*>.*?<\/svg><span>([^<]+)<\/span>/g)) assert(title === label && TEXT.en['nav.' + page] === label, page);
for (const [, page] of read('launcher_ui/index.html').matchAll(/data-page="(\w+)"/g)) assert('nav.' + page in TEXT.en, page);
for (const id of english) assert(built.some((b) => b.test(id)) || code.includes("'" + id.replace(/\.(one|many)$/, '') + "'") || code.includes("'" + id + "'"), id + ' is used');

// The sentences the launcher sends: still written that way in C++ (otherwise the player would see them in English).
// Prepare's sentences and the join controller's steps are written in the SixM repository.
const written = (code) => code.replace(/"\s*\n\s*"/g, '').replace(/((?:\\x[0-9a-f]{2})+)("")?/gi, (m, bytes) => Buffer.from(bytes.replaceAll('\\x', ''), 'hex').toString('utf8')).replaceAll('\\"', '"').replaceAll('\\\\', '\\');
const cpp = written(['backend.cpp', 'account_store.hpp', 'connection_check.hpp', 'update_notice.hpp', 'mods.cpp', 'folder_hint.hpp', 'host_catalog.cpp', 'verified_files.hpp', 'starting_save.hpp', 'graphics.cpp'].map(read).join('\n'));
// (setup.said.save.* are labels of service.json's starting_saves.) Values, and where C++ puts a sentence together from pieces.
const seams = /\{\w+\}|account service| is ready\. |(?<= is missing| is blocking it\)| was changed)|(?<=installations only; )|(?<=SixM cannot reach the )(?:host|game)|(?<=^Choose )(?=the folder )|(?<=\.exe|launcher in it)(?=\.$)/;
for (const id of english.filter((x) => x.includes('.said.') && !x.includes('.service.') && !x.startsWith("setup.said.save.") && !x.startsWith('prepare.') && !/^play\.said\.(step|end|start)\./.test(x)))
  for (const piece of TEXT.en[id].split(seams)) assert(piece.trim().length < 5 || cpp.includes(piece.trim()), id + ': "' + piece + '" is in the C++ source');
const known = new Set(Object.values(TEXT.en));
// And the other way round: every sentence of the account methods, the sign-in problem panel and the update message has an id.
const backend = read('backend.cpp'), account = backend.slice(backend.indexOf('reg("launcher.account"'), backend.indexOf('reg("launcher.account_dev"'));
const passwordForm = ['unknown action', 'Open the SixM website to manage your account.', "That doesn't look like an email address."]; // development service only
const sent = [...account.matchAll(/r\.reject\("\w+", "([^"]+)"/g)].map((m) => m[1]);
assert(sent.length > 12);
for (const text of sent) assert(passwordForm.includes(text) || known.has(text) || known.has(text + '{reason}.'), 'launcher.account: ' + text);
const literals = (file, from, to) => { const t = read(file); const at = t.indexOf(from); return [...t.slice(at, t.indexOf(to, at)).matchAll(/"((?:[^"\\]|\\.)*)"/g)].map((m) => m[1]).filter((x) => x.includes(' ') && x.trim().length > 8); };
const advice = literals('connection_check.hpp', 'inline Advice advice(', '\n}');
assert(advice.length > 25);
for (const text of advice) assert(known.has(text), 'problem panel: ' + text);
const updates = literals('update_notice.hpp', 'inline UpdateBanner update_banner(', '\n}').filter((x) => !x.startsWith(' is ready'));
assert.equal(updates.length, 5);
for (const text of updates) assert(known.has('SixM {version} is ready. ' + text), 'update: ' + text);

// The same for Play, the mod question and Installations: what these functions refuse, warn or label has an id.
{
  const spanish = vm.runInNewContext(block + '\n(tr)');
  spanish.use('es');
  const untranslated = [];
  const all = Object.fromEntries(['backend.cpp', 'mods.cpp', 'host_catalog.cpp', 'graphics.cpp'].map((name) => [name, read(name).replace(/"\s*\n\s*"/g, '')]));
  const part = (file, from, to = '\n}') => { const t = all[file], at = t.indexOf(from); assert(at >= 0, from); return t.slice(at, t.indexOf(to, at + from.length)); };
  const check = (what, code, shape, least) => {
    const found = [...code.matchAll(shape)].map((m) => written(m[1])).filter((x) => x.includes(' ') && /[a-z]/.test(x) && !x.endsWith(' ...') && !/^ build, because /.test(x)).map((x) => (x.startsWith(' is prepared') ? 'VODKA' + x : x.trim()));
    assert(found.length >= least, what + ': ' + found.length + ' sentences');
    for (const text of found) if (!known.has(text) && spanish.said(text) === text) untranslated.push(what + ': ' + text);
  };
  const text = '"((?:[^"\\\\]|\\\\.)*)"';
  const refusal = new RegExp('(?:fail|reject)\\("\\w+", ' + text + '\\)', 'g'), failed = new RegExp('(?:last_error|error|message|why) = ' + text + '[;,]', 'g'), any = new RegExp(text, 'g');
  check('Join', part('backend.cpp', 'bool Backend::runtime_connect('), refusal, 14);
  check('Join', part('backend.cpp', 'bool Backend::runtime_connect('), failed, 4);
  check('Join', part('backend.cpp', 'void Backend::request_runtime_ticket('), /fail\("([^"]+)"\)/g, 4);
  check('Join', all['backend.cpp'], /set_conn\("(?:failed|launching)", "([^"]+)"\)/g, 9);
  check('Join', part('backend.cpp', 'bool Backend::connect('), failed, 5);
  check('Play offline', part('backend.cpp', 'bool Backend::runtime_play_offline('), refusal, 8);
  check('Folders', part('backend.cpp', 'bool Backend::folders_ready('), failed, 1);
  check('Installations', part('backend.cpp', 'reg("launcher.install"', '\n    reg("'), refusal, 15);
  check('Starting save', part('backend.cpp', 'reg("launcher.starting_save"', '\n    reg("'), refusal, 6);
  check('Installations', part('backend.cpp', 'void Backend::install_update('), refusal, 2);
  check('Prepare', part('backend.cpp', 'bool Backend::prepare_install('), failed, 8);
  check('Status', part('backend.cpp', 'Value Backend::multiplayer_status('), new RegExp('out\\("\\w+", ' + text, 'g'), 11);
  check('Status', part('backend.cpp', 'Value Backend::multiplayer_status('), /"((?:[^"\\]|\\.)*[a-z)]\.)"/g, 14);
  check('Status', part('backend.cpp', 'Value compatibility('), /"((?:[^"\\]|\\.)*\.)"/g, 6);
  check('Checks', part('backend.cpp', 'Value Backend::validate_install('), /"([A-Z](?:[^"\\]|\\.)*\.)"/g, 5);
  check('Folder', part('backend.cpp', 'Value inspect_host(') + part('backend.cpp', 'Value inspect_game('), /"([A-Z][^"]* [^"]*\.)"/g, 4);
  check('Hosts', part('backend.cpp', 'const HostKind kHosts[]', '\n};'), /"([A-Z][^"]*\.)"/g, 7);
  check('Hosts', all['host_catalog.cpp'], /"([^"]*(?: instead|press Prepare again)\.)"/g, 7);
  check('Graphics', part('graphics.cpp', 'adapter_for('), failed, 3);
  check('Mod question', part('mods.cpp', 'Value policy_check('), /"([A-Z][^"]*\.)"/g, 7);
  check('Mod question', part('mods.cpp', 'Policy parse_policy('), /note = "([^"]+)"/g, 2);
  assert.deepEqual(untranslated, []);
}

// A text that starts or ends with a space is put next to another one.
const edges = (x) => [/^ /.test(x), / $/.test(x)];
for (const language of Object.keys(TEXT)) for (const id of Object.keys(TEXT[language])) assert.deepEqual(edges(TEXT[language][id]), edges(TEXT.en[id]), language + ' ' + id);

// An id written twice in one language: the second one would silently replace the first.
for (const part of block.split(/^  (?=\w+: \{$)/m).slice(1)) {
  const ids = [...part.matchAll(/^    '([\w.-]+)':/gm)].map((m) => m[1]);
  assert(ids.length > 500);
  assert.deepEqual(ids.filter((id, i) => ids.indexOf(id) !== i), []);
}

// tr: values, elements as values, counts, English for a missing text, an unknown language.
assert.equal(tr('account.switched', { name: 'A{name}$&' }), 'Switched to A{name}$&');
assert.equal(tr.count('stream.sound', 1), '1 sound');
assert.equal(tr.count('stream.sound', 2), '2 sounds');
const el = {};
assert(tr.nodes('account.browser.text', { button: el }).includes(el));
assert.equal(tr.said('No internet connection'), 'No internet connection');
assert.equal(tr.use('es'), true);
assert.equal(tr.use('es'), false, 'no change');
// Until the player chooses, Windows' language: any Spanish; English where this page has no texts.
assert.equal(tr.use('es-MX'), false, 'Spanish of Mexico');
assert.equal(tr.use('de-DE'), true);
assert.equal(tr.language, 'en');
assert.equal(tr.use(undefined), false, 'no language known: English');
assert.equal(tr.use('es'), true);
assert.equal(tr('account.title'), 'Cuenta');
assert.equal(tr('play.title'), 'Encuentra un servidor y juega');
delete TEXT.es['account.title'];
assert.equal(tr('account.title'), 'Account');
assert.equal(tr.said("Can't reach the SixM account service: Your DNS is blocking SixM sign-in."), 'No se puede conectar con el servicio de cuentas de SixM: Tu DNS bloquea el inicio de sesión de SixM.');
assert.equal(tr.said('Close the game before switching accounts. Then add the account again.'), 'Cierra el juego antes de cambiar de cuenta. Después, añade la cuenta de nuevo.');
assert.equal(tr.said('SixM 0.2.47 is ready. Restart to update'), 'SixM 0.2.47 está listo. Reinicia para actualizar');
assert.equal(tr.said('SixM 0.2.47 is ready. SixM restarts to update when you leave the game.'), 'SixM 0.2.47 está listo. SixM se reiniciará para actualizarse cuando salgas del juego.');
assert.equal(tr.said('Something new.'), 'Something new.');
// Put together from several sentences, a label in front, a value that is a sentence, an unknown part in between.
assert.equal(tr.said('LarpCity 1.3.1 is prepared for SixM. SixM hasn\'t tested LarpCity 1.3.1 yet: it should work; tell us if something breaks.'),
  'LarpCity 1.3.1 está preparado para SixM. SixM todavía no ha probado LarpCity 1.3.1: debería funcionar; avísanos si algo falla.');
assert.equal(tr.said('Setup required: Press Prepare once for this installation (from your VODKA RDNA folder, no ZIP).'),
  'Falta prepararla: Pulsa Preparar una vez con esta instalación (desde tu carpeta de VODKA RDNA, sin ZIP).');
assert.equal(tr.said('Host setup stopped: Close the game, then retry.'), 'La preparación se detuvo: Cierra el juego y vuelve a intentarlo.');
assert.equal(tr.said("SixM can't work with this VIctory build, because it has no way to load mods; install Vodka Continued 1.1.1 instead."), 'SixM no puede funcionar con esta versión de VIctory, porque no tiene forma de cargar mods; instala Vodka Continued 1.1.1 en su lugar.');
assert.equal(tr.said('Choose the host folder. Something new. Choose the game folder.'), 'Elige la carpeta del host. Something new. Elige la carpeta del juego.');
assert.equal(tr.said('Choose something new.'), 'Choose something new.');
// An error goes by its code (errors.json): a newer title or fix is still the same error; a server's reason stays as it was sent.
assert.equal(tr.said('SIXM-NET-1001: Connection to the server was lost. Client disconnected before completing the session. See C:\\x. The game stays open. Press Join to reconnect.'),
  'SIXM-NET-1001: Se perdió la conexión con el servidor. El juego sigue abierto. Pulsa Entrar para volver a conectarte.');
assert.equal(tr.said('SIXM-NET-1002: The server ended the session. The server ended the session: No racing in town. Read the reason shown with this error.'),
  'SIXM-NET-1002: El servidor terminó la sesión. The server ended the session: No racing in town. Lee el motivo que aparece con este error.');
assert.equal(tr.said('SIXM-NEW-9999: Something new.'), 'SIXM-NEW-9999: Something new.');
// The join controller's wait for the game (Freeroam-Join.ps1 Get-RuntimeWaitText).
assert.equal(tr.said("Waiting for a playable character (3 min elapsed). The first launch can spend 30-45 minutes preparing shaders. If you can already walk around in the game, SixM can't get into this port version: choose another port in Installations."),
  'Esperando a tener un personaje jugable (3 min). El primer inicio puede tardar entre 30 y 45 minutos en preparar los shaders. Si ya puedes caminar por el juego, SixM no puede entrar en esta versión del port: elige otro port en Instalaciones.');
// A drive with a fault, named by the start (Private-Pair.ps1).
assert.equal(tr.said('Game startup failed: Windows reports a fault on drive E:. Check the drive or copy the game to another one. See D:\\x\\sixm-start.err.'),
  'El juego no se pudo iniciar: Windows avisa de un fallo en la unidad E:. Revisa la unidad o copia el juego a otra. Mira D:\\x\\sixm-start.err.');
// Why a server ended the session, as the join controller words it: with staff's own text and where the logs are.
const ended = (why) => tr.said('SIXM-NET-1002: The server ended the session. The server ended the session: ' + why + '. See C:\\x y\\run. Read the reason shown with this error.');
const endedEs = (why) => 'SIXM-NET-1002: El servidor terminó la sesión. El servidor terminó la sesión: ' + why + '. Mira C:\\x y\\run. Lee el motivo que aparece con este error.';
assert.equal(ended('the server is full'), endedEs('el servidor está lleno'));
assert.equal(ended('you were removed from the server (No racing in town)'), endedEs('te expulsaron del servidor (No racing in town)'));
assert.equal(ended('you were removed from the server. The game stays open; press Join to reconnect'), endedEs('te expulsaron del servidor. El juego sigue abierto; pulsa Entrar para volver a conectarte'));
assert.equal(ended('a reason from a newer server'), endedEs('a reason from a newer server'));
// Every code the launcher itself uses has a title and a fix.
for (const [code] of (read('play_report.hpp') + read('backend.cpp')).matchAll(/SIXM-[A-Z]+-\d{4}/g)) assert('error.' + code in TEXT.en && 'error.' + code + '.fix' in TEXT.en, code);
assert.equal(tr.said(''), '');
for (const other of ['xx', 'constructor', null, undefined]) { tr.use(other); assert.equal(tr.language, 'en'); assert.equal(tr('problem.retry'), 'Try again'); }
// The choice is a launcher setting: the page's own storage is a folder of this launcher process and goes when it closes.
assert(/saveSetting\(\{ language: /.test(code) && !code.includes('sixm.language'));
// The Language row shows once every text the page has is translated; until then a kept choice is English, except in the self-test.
assert(code.includes('const LANGUAGE_ROW = LANGUAGE_READY || SELFTEST;'));
assert(code.includes("LANGUAGE_ROW ? settingRow('Language'") && code.split("settingRow('Language'").length === 2);
assert(code.includes("tr.use(LANGUAGE_ROW ? S.settings.language || (SELFTEST ? 'en' : navigator.language) : 'en')") && code.split('tr.use(').length === 2);
for (const part of ['settings_.language = s->get_string("language"', '{"language", settings_.language}', 'p.find("language")']) assert(backend.includes(part), 'backend.cpp keeps the language: ' + part);
console.log('language passed');
