// SixM launcher page. Every action is a request to the native launcher ("launcher.*"); live state
// arrives as events. The page shows exactly what the launcher knows: servers come from the SixM
// directory (A009), from the player's own list, or (developer mode) from this PC.
'use strict';

const params = new URLSearchParams(location.search);
const SELFTEST = params.has('selftest');

// ---- texts ----------------------------------------------------------------------------------
// The page's texts by id: tr('account.title'). One place for joined values: tr('account.switched', { name }); {name} marks
// a value, tr.nodes() takes elements as values, tr.count() picks .one or .many. A text missing from the chosen language
// shows in English. %auth%, %site% and %chat% are this distribution's services (service.json). The part before the first dot is one thing the player sees (a page, a question, a message): a language
// has all of it or none, so nothing shows half translated (tests/language_test.cjs). Texts not listed here are English.
// ".said.": sentences the launcher itself (C++), Prepare and the join controller send; tr.said(text) finds them by their
// English text, and errors by their code.
const TEXT = {
  en: {
    'nav.home': 'Play',
    'nav.servers': 'Servers',
    'nav.favourites': 'Saved Servers',
    'nav.hosting': 'Host a Server',
    'nav.character': 'Character',
    'nav.installations': 'Installations',
    'nav.graphics': 'Graphics',
    'nav.controls': 'Controls',
    'nav.mods': 'Mods',
    'nav.performance': 'Performance',
    'nav.diagnostics': 'Diagnostics',
    'nav.account': 'Account',
    'nav.developer': 'Developer',
    'nav.settings': 'Settings',
    'nav.sign_in': 'Sign in',
    'nav.signing_in': 'Signing in…',
    'nav.offline': 'Offline',
    'nav.sixm': 'SixM account',

    'account.title': 'Account',
    'account.none.title': 'SixM accounts',
    'account.none.text': 'Accounts are not set up in this launcher yet. You can still play on servers that do not need one.',
    'account.manage': 'Manage account',
    'account.unverified': ' · not verified',
    'account.hover': 'Hover to show',
    'account.profile': 'Profile',
    'account.username': 'Public username',
    'account.username.choose': 'Choose a unique username to join multiplayer.',
    'account.username.about': 'Other players see this name. It must be unique.',
    'account.username.saved': 'Display name saved',
    'account.save': 'Save',
    'account.id': 'Player ID',
    'account.id.about': 'Your permanent SixM ID. It never changes, even if your name does.',
    'account.id.copied': 'Player ID copied',
    'account.copy': 'Copy',
    'account.avatar': 'Avatar',
    'account.avatar.about': 'Choose it on the website; it shows here and on every SixM page.',
    'account.since': 'Member since',
    'account.servers': 'Servers',
    'account.servers.about': 'Servers that take SixM accounts sign you in when you join, with a short-lived pass that works only on that server. Your password is never sent to a server.',
    'account.session': 'Session',
    'account.devices': 'Devices',
    'account.devices.about': 'Your account page lists every browser and launcher signed in, and can sign any of them out.',
    'account.devices.see': 'See devices',
    'account.sign_out': 'Sign out',
    'account.sign_out.about': 'Signs this launcher out of this account, ends its session and removes it from this PC. Other saved accounts stay.',
    'account.signed_out': 'Signed out',
    'account.switch': 'Switch account',
    'account.switch.to': 'Switch',
    'account.switched': 'Switched to {name}',
    'account.add': 'Add another account',
    'account.said.full': 'Five accounts are saved on this PC. Remove one to add another.',
    'account.add.about': 'Sign in with another SixM account. You stay signed in to this one and can switch back without a password.',
    'account.add.button': 'Add account',
    'account.saved.unnamed': 'SixM account',
    'account.saved.that': 'that account',
    'account.saved.id': 'ID {id}',
    'account.saved.current': 'ID {id} · signed in',
    'account.saved.expired': 'ID {id} · signed out, sign in again',
    'account.saved.in_use': 'In use',
    'account.saved.sign_in': 'Sign in',
    'account.saved.remove': 'Remove from this PC',
    'account.saved.remove.about': 'Forget this account on this PC. It signs this PC out of it; the account itself stays.',
    'account.saved.removed': 'Removed from this PC',
    'account.saved.title': 'Accounts on this PC',
    'account.browser.title': 'Finish in your browser',
    'account.browser.text': 'We opened the SixM website. Sign in there and choose {button}. This page updates by itself.',
    'account.browser.button': 'Sign in to the launcher',
    'account.browser.waiting': 'Waiting for the browser…',
    'account.browser.cancel': 'Cancel',
    'account.browser.closed': 'Browser didn\'t open? {copy}',
    'account.browser.copy': 'Copy the link',
    'account.browser.copied': 'Link copied: paste it into your browser',
    'account.sign_in.title': 'Sign in to SixM',
    'account.sign_in.again': 'Sign in again as {name}',
    'account.sign_in.back': 'Back to {name}',
    'account.sign_in.text': 'Sign in on the SixM website in your browser. The launcher never sees your password.',
    'account.sign_in.other': 'Sign in on the SixM website with the other account. If the website shows your current account, choose “Use another account” there.',
    'account.sign_in.ended': 'The saved session for {name} has ended. Sign in on the SixM website with that account.',
    'account.sign_in.button': 'Sign in with your browser',
    'account.sign_in.opening': 'Opening your browser…',
    'account.sign_in.new': 'New to SixM? {create}',
    'account.sign_in.create': 'Create an account',
    'account.said.closed': 'Accounts aren’t open yet.',
    'account.said.not_set_up': 'SixM accounts are not set up in this launcher yet.',
    'account.said.signed_out': 'You were signed out: from the website, by a password or email change, or because the account was deleted. Sign in again.',
    'account.said.interrupted': 'Connection interrupted. Showing your last verified profile.',
    'account.said.unreachable': 'Can\'t reach the SixM account service: {reason}.',
    'account.said.rate_limited': 'Too many attempts. Wait a minute and try again.',
    'account.said.refused': 'That email and password don\'t match.',
    'account.said.name': 'Display names are 3-24 letters, digits, spaces, \'.\', \'_\' or \'-\'.',
    'account.said.http': 'The account service answered HTTP {status}.',
    'account.said.cancelled': 'Sign-in was cancelled in the browser.',
    'account.said.timeout': 'The browser sign-in timed out. Try again.',
    'account.said.failed': 'Signing in through the browser failed: {reason}.',
    'account.said.malformed': 'the browser returned a malformed code',
    'account.said.no_code': 'Windows could not generate a sign-in code.',
    'account.said.no_listen': 'The launcher could not listen on 127.0.0.1 for the browser\'s answer.',
    'account.said.no_browser': 'Windows could not open your browser.',
    'account.said.no_sign_in': 'Browser sign-in is not available: {reason}.',
    'account.said.no_website': 'The SixM website is not available: {reason}.',
    'account.said.answered': 'the account service answered HTTP {status}',
    'account.said.changed': 'the account service changed',
    'account.said.issuer': 'unexpected account issuer',
    'account.said.website': 'unexpected account website',
    'account.said.none': 'this account service has no website for signing in',
    'account.said.unsafe': 'the account service named an unsafe website',
    'account.said.insecure': 'the account service named an insecure website',
    'account.said.pages': 'the account service\'s website pages are missing',
    'account.said.not_reachable': 'the account service is not reachable',
    'account.said.no_answer': 'the account service did not answer in time',
    'account.said.not_found': 'the account service\'s host name was not found',
    'account.said.request': 'account service request failed (WinHTTP error {code})',
    'account.said.cut': 'account service response was interrupted',
    'account.said.busy_prepare': 'Wait for Prepare to finish before switching accounts.',
    'account.said.busy_join': 'A join is in progress. Wait for it to finish or cancel it before switching accounts.',
    'account.said.busy_game': 'Close the game before switching accounts.',
    'account.said.busy_add': '{why} Then add the account again.',
    'account.said.not_saved': 'That account is no longer saved on this PC.',
    'account.said.superseded': 'Another sign-in happened meanwhile.',
    'account.said.ended': 'The session for {name} has ended. Sign in again.',
    'account.said.current': 'This is the account you are signed in with. Use Sign out.',
    'account.said.join_sign_in': 'Sign in and verify your SixM account to join this server.',
    'account.said.join_name': 'Choose a unique public username in Account before joining.',
    'account.said.sign_in_first': 'Sign in first.',
    // Sent by the account service itself (sixm-accounts).
    'account.said.service.code': 'This sign-in code is invalid, used or expired. Start again from the launcher.',
    'account.said.service.ended': 'This account can no longer sign in.',
    'account.said.service.change': 'That change was not accepted.',

    'problem.retry': 'Try again',
    'problem.checking': 'Checking…',
    'problem.copy': 'Copy details',
    'problem.copied': 'Details copied. Send them to SixM support.',
    'problem.said.offline': 'No internet connection',
    'problem.said.offline.text': 'Windows reports that this PC has no internet connection.',
    'problem.said.dns': 'Your DNS is blocking SixM sign-in',
    'problem.said.dns.text': 'Your DNS gives a wrong address for %auth%. Your account is fine.',
    'problem.said.redirected': 'Your internet connection is blocking SixM sign-in',
    'problem.said.redirected.text': 'Your internet provider or DNS sends %auth% to an address that is not SixM\'s. SixM and your account are fine.',
    'problem.said.not_found': 'The address of SixM sign-in was not found',
    'problem.said.not_found.text': 'SixM\'s sign-in may be down right now. If other players can sign in, your DNS or a web filter is holding back %auth%.',
    'problem.said.down': 'SixM cannot be reached',
    'problem.said.down.text': 'SixM\'s sign-in may be down right now. If other players can sign in, something on this PC or its network is in the way.',
    'problem.said.other_site': 'A web filter is blocking SixM sign-in',
    'problem.said.other_site.text': 'Another site answered instead of %auth%, so SixM stopped. Your account is fine.',
    'problem.said.inspected': 'Something is opening SixM\'s secure connection',
    'problem.said.inspected.text': 'Windows does not trust the certificate it received. This is usually antivirus web protection, or a work or school network.',
    'problem.said.clock': 'Check the date and time on this PC',
    'problem.said.clock.text': 'The clock of this PC is wrong, so Windows does not accept the certificate of %auth%.',
    'problem.said.certificate': 'SixM sign-in has a certificate problem',
    'problem.said.certificate.text': 'SixM\'s sign-in may be down right now: the certificate of %auth% is not valid today.',
    'problem.said.cut': 'The sign-in connection was cut off',
    'problem.said.cut.text': 'SixM\'s sign-in may be down right now. If other players can sign in, a web filter, a VPN or antivirus web protection is in the way.',
    'problem.said.busy': 'SixM sign-in did not answer',
    'problem.said.busy.text': 'SixM\'s sign-in may be down right now: the connection works, but there was no answer in time.',
    'problem.said.do.filter': 'Turn off the web filter of your internet provider or router (Safe Browsing, Advanced Security, Parental Control), or allow %auth% in it.',
    'problem.said.do.dns': 'Change your DNS: Windows Settings > Network & internet > your connection > DNS server assignment > Edit > Manual > IPv4 > Preferred DNS 1.1.1.1.',
    'problem.said.do.doh': 'On Windows 11, set DNS over HTTPS to On (automatic template) in the same window: some providers change plain DNS answers.',
    'problem.said.do.around': 'A VPN gets around the block too.',
    'problem.said.do.hotspot': 'Try a phone hotspot. If sign-in works there, your home connection is blocking SixM.',
    'problem.said.do.antivirus': 'In your antivirus, allow %auth% in web protection (HTTPS scanning). Leave the antivirus on.',
    'problem.said.do.vpn': 'If you use a VPN, turn it off and try again.',
    'problem.said.do.cable': 'Check your network cable or Wi-Fi.',
    'problem.said.do.firewall': 'If other sites open, allow SixM in your firewall.',
    'problem.said.do.others': 'If other sites open, SixM may be down right now. Check %chat%.',
    'problem.said.do.windows': 'Install the latest Windows updates.',
    'problem.said.do.clock': 'Windows Settings > Time & language > Date & time > Sync now.',
    'problem.said.do.set_clock': 'If the date or time of this PC is wrong, set it: Windows Settings > Time & language > Date & time > Sync now.',
    'problem.said.do.wait': 'Wait a few minutes, then try again. For news about outages, check %chat%.',
    'problem.said.do.proxy': 'Windows is set to use a proxy. If you did not set it, turn it off: Settings > Network & internet > Proxy.',

    'story.label': 'No story save',
    'story.title': 'You have no story save yet',
    'story.text': 'Joining now starts the first mission instead of the server. You need a save from free roam.',
    'story.chapter': 'Choose a starting save',
    'story.offline': 'Play offline and save in free roam',
    'story.offline.failed': 'The game could not be started.',
    'story.join': 'Join anyway',
    'story.back': 'Go back',

    'stream.label': 'Server content',
    'stream.title': '{server} sends its own content',
    'stream.size': '{size}: {files}.',
    'stream.size.needed': '{size}: {files}. {needed} of it is needed to play here.',
    'stream.sound.one': '{n} sound', 'stream.sound.many': '{n} sounds',
    'stream.texture.one': '{n} texture', 'stream.texture.many': '{n} textures',
    'stream.model.one': '{n} model', 'stream.model.many': '{n} models',
    'stream.text': 'Files only, never programs. SixM checks every file and builds the game files on your PC from your own game. Restart the game before switching servers with custom models. Files stay in the cache until cleared.',
    'stream.remember': ' Remember for this server',
    'stream.all': 'Download and join',
    'stream.required': 'Only what is needed ({size})',
    'stream.none': 'Join without it',
    'stream.leave': 'Don’t join',
    'stream.back': 'Go back',

    'update.trouble': 'SixM {version} is out, but this PC could not update itself: {why}',
    'update.trouble.days': 'SixM could not check for updates for several days: {why}',
    'update.get': 'Get it from %site%',
    'update.trouble.offline': 'no internet connection was found.',
    'update.trouble.connection': 'the connection to the download server keeps breaking.',
    'update.trouble.proxy': 'a proxy refused the connection.',
    'update.trouble.certificate': 'the download server\'s certificate was refused. Check that the date and time of this PC are right.',
    'update.trouble.server': 'the download server did not answer properly.',
    'update.trouble.blocked': 'this network blocks the download server.',
    'update.trouble.signature': 'this network answered instead of the download server. Sign in to the network, or try another one.',
    'update.trouble.disk': 'there is not enough free disk space. Free 2 GB on the drive SixM is on.',
    'update.trouble.folder': 'SixM cannot write to its own folder.',
    'update.trouble.antivirus': 'antivirus software blocked it. Allow SixM in your antivirus.',
    'update.trouble.policy': 'Windows does not allow the installer to run on this PC.',
    'update.trouble.installer': 'the installation did not finish.',
    'update.trouble.elsewhere': 'SixM is installed in another folder too.',
    'update.trouble.webview': 'Microsoft WebView2 could not be installed.',
    'update.trouble.stopped': 'its updater was closed. Close SixM and open it again.',
    'update.trouble.unknown': 'the reason is not known.',
    'update.restart': 'Restart',
    'update.restart.now': 'Restart now',
    'update.hide': 'Hide until SixM restarts',
    'update.hide.label': 'Hide the update message',
    'update.said.ready': 'SixM {version} is ready. Restart to update',
    'update.said.setup': 'SixM {version} is ready. SixM restarts to update when preparing your game copy has finished.',
    'update.said.game': 'SixM {version} is ready. SixM restarts to update when you leave the game.',
    'update.said.game_open': 'SixM {version} is ready. SixM restarts to update when you close the game.',
    'update.said.server': 'SixM {version} is ready. SixM restarts to update when the local test server stops.',

    'mods.label': 'Mods not permitted',
    'mods.title': '{server} does not permit your mods',
    'mods.rules': 'Server rules: {rules}. {summary}',
    'mods.about': 'Your saved preset is not changed. A choice here applies to this join only.',
    'mods.join': 'Join with {preset}',
    'mods.off': 'Turn off {name} for this join',
    'mods.off.many': '{n} extensions',
    'mods.back': 'Go back',

    'play.state.idle': 'Not playing',
    'play.state.launching': 'Starting',
    'play.state.handshaking': 'Joining',
    'play.state.connected': 'Playing',
    'play.state.disconnecting': 'Leaving',
    'play.state.failed': 'Could not join',
    'play.nearby': ' · {n} nearby',
    'play.see_details': 'See details',
    'play.leave': 'Leave',
    'play.cancel': 'Cancel',
    'play.now': 'Now playing',
    'play.joining': 'Joining',
    'play.title': 'Find a server and play',
    'play.about': 'Browse community servers, compare latency and join in one click.',
    'play.joined': 'Joined in {ms} ms.',
    'play.joined.nearby': 'Joined in {ms} ms · {n} players nearby.',
    'play.connecting': 'Connecting…',
    'play.leave_server': 'Leave server',
    'play.play': 'Play',
    'play.browse': 'Browse servers',
    'play.target': 'Joins {server}',
    'play.target.ping': 'Joins {server} · {ms} ms',
    'play.saves.title': 'Back up your saves first. ',
    'play.saves.text': 'Online play changes your game world (start point, home, vehicles).',
    'play.saves.ok': 'Got it',
    'play.failed': 'The last attempt to join failed.',
    'play.update': 'Restart to update',
    'play.update.by_hand': 'Close SixM and open it again to update it. If that does not help, install the newest SixM from %site%.',
    'play.open_install': 'Open installation',
    'play.recent': 'Continue playing',
    'play.popular': 'Popular servers',
    'play.all': 'View all servers →',
    'play.add.text': 'Add the compatibility host and game you installed to play.',
    'play.add': 'Add installation',
    'play.installation': 'Installation',
    'play.uses': 'Play uses {name}',
    'play.preset': 'Graphics preset',
    'play.mod_preset': 'Mod preset',
    'play.mod_preset.set': 'Mod preset: {name}',
    'play.mods': 'Mods ',
    'play.mods.none': 'No extensions',
    'play.mods.refused': 'Not permitted on {server}',
    'play.mods.problems': '{n} of {all} not usable',
    'play.mods.ok': '{n} approved',
    'play.profile': 'Launch profile',
    'play.host': 'Host',
    'play.graphics': 'Graphics',
    'play.multiplayer': 'Multiplayer',
    'play.checking': 'SixM is still checking your folders. Try again in a moment.',
    'play.offline': 'Play offline',
    'play.offline.about': 'Start the game without joining a server. Join later to go online with it.',
    'play.offline.failed': 'The game could not be started.',
    'play.server': 'Server',
    'play.server.none': 'None selected',
    'play.prepare': 'Prepare',
    'play.details': 'Details',
    'play.installations': 'Installations',
    'play.installations.open': 'Open installations',
    'play.current': 'Currently playing',
    'play.reconnecting': 'Reconnecting (try {n} of {all})',
    'play.reconnecting.stop': 'Stop reconnecting',
    'play.performance': 'Performance',
    'play.logs': 'Logs',
    'play.leave.title': 'Leave this server?',
    'play.leave.text': 'Disconnect from {server}? You can join another session from the launcher.',
    'play.latency': 'Latency',
    'play.players': 'Players',
    'play.cpu': 'Game CPU',
    'play.gpu': 'Game GPU',
    'play.repair': 'Repair SixM',
    'play.repair.title': 'Repair SixM?',
    'play.repair.text': 'SixM closes, downloads its files for this version again and opens. Allow SixM in your antivirus first, or it may remove the file again.',
    'play.repair.ok': 'Repair',
    'play.repair.by_hand': 'Install SixM again from %site% (allow SixM in your antivirus first).',
    'play.repair.failed': 'SixM could not start the repair.',
    'play.list.off': 'No server directory is set up for this launcher yet. Add a server by its address to play on it.',
    'play.list.loading.text': 'Loading the server list…',
    'play.list.error': 'The server list is not available right now ({reason}). You can still add a server by its address.',
    'play.list.empty': 'The directory has no public servers right now. You can add a server by its address.',
    'play.list.loading': 'Loading servers',
    'play.list.none': 'No servers listed',
    'play.list.add': 'Add a server',
    'play.sample': 'This is a sample listing.',
    'play.owner': 'Ask the owner for the server address, port and TLS key.',
    'play.files.missing': 'The packaged runtime is missing or differs from this launcher. Choose Repair SixM in Settings.',
    'play.files.folder': 'SixM was not found. Choose its folder in Settings.',
    'play.requirements': 'The selected installation does not meet this server’s requirements.',
    'play.preset.set': 'Graphics preset: {name}',

    'row.join': 'Join',
    'row.leave': 'Leave',
    'row.leaving': 'Leaving…',
    'row.cancel': 'Cancel',
    'row.sample': 'Sample',
    'row.listing': 'Listing only',
    'row.sample.join': 'Sample listing',
    'row.owner': 'Owner connection details required',
    'row.busy': 'Leave the current server first',
    'row.star': 'Add to favourites',
    'row.unstar': 'Remove from favourites',
    'row.star.label': 'Favourite {server}',
    'row.modded': 'Modded',
    'row.developer': 'Developer',
    'row.advertises': 'The server advertises: {rules}',
    'row.official': '✓ SixM official',
    'row.official.online': '✓ Official SixM',
    'row.official.about': 'SixM release listing with a pinned server key',
    'row.mine': 'My server',
    'row.sample.about': 'Invented listing for development. It cannot be joined.',
    'row.this_pc': 'This PC',
    'row.added': 'Added',
    'row.kind.official': 'SixM server',
    'row.kind.community': 'Community server',
    'row.requires': 'Requires {what}',
    'row.met': 'Requirements met',
    'row.incompatible': 'Not compatible',
    'row.check': 'Check requirements',
    'row.ping.sample': 'Sample data',
    'row.ping.checking': 'Checking',
    'row.ping.offline': 'Offline',
    'row.ping.query': 'Round trip to the server',
    'row.ping.connect': 'Connection time',

    'setup.title': 'Installations',
    'setup.count.one': '{n} installation', 'setup.count.many': '{n} installations',
    'setup.add': 'Add installation',
    'setup.active': 'Active',
    'setup.active.about': 'Used by Play',
    'setup.empty': 'No installation yet',
    'setup.empty.text': 'Add the host and game you installed. SixM plays from its own copy.',
    'setup.name': 'Installation name',
    'setup.renamed': 'Renamed',
    'setup.host': 'Compatibility host',
    'setup.preset': 'Graphics preset',
    'setup.browse': 'Browse…',
    'setup.browse.hint': 'Choose the installed folder with Browse.',
    'setup.detect': 'Detect',
    'setup.searching': 'Searching…',
    'setup.matches.one': 'Found {n} installation.', 'setup.matches.many': 'Found {n} installations.',
    'setup.choices': 'Choose an installation',
    'setup.choices.more': 'Available installations',
    'setup.choice.unknown': '· unknown version',
    'setup.choice.selected': ' · Selected',
    'setup.choice.best': ' · Recommended',
    'setup.choice.unreviewed': ' · Unreviewed',
    'setup.choice.no_save': ' · Start the game and save once',
    'setup.games': 'Game installations',
    'setup.game': 'Game {version}',
    'setup.use': 'Use for Play',
    'setup.uses': 'Play uses {name}',
    'setup.validate': 'Validate',
    'setup.validated': 'Installation is ready.',
    'setup.checks.one': '{n} check need attention.', 'setup.checks.many': '{n} checks need attention.',
    'setup.duplicate': 'Duplicate',
    'setup.duplicated': 'Installation duplicated',
    'setup.remove': 'Remove',
    'setup.remove.title': 'Remove {name}?',
    'setup.remove.text': 'SixM forgets this installation. Your game, your host folders and your saves are not deleted.',
    'setup.remove.copy': ' The prepared host copy stays in your launcher profile until you delete it yourself.',
    'setup.removed': 'Installation removed',
    'setup.step1': '1. Choose a host',
    'setup.copy': 'SixM copy',
    'setup.version': 'Detected version',
    'setup.version.unknown': 'Unknown',
    'setup.original': 'Original folder',
    'setup.original.unknown': 'Folder unavailable or unknown build',
    'setup.original.check': 'Check version',
    'setup.original.update': 'Update SixM copy to {version}',
    'setup.runtime': 'Runtime',
    'setup.card': 'Graphics card',
    'setup.last': 'Last launch',
    'setup.last.never': 'Never',
    'setup.custom': 'Host name',
    'setup.custom.about': 'What to call this host.',
    'setup.custom.mine': 'My host',
    'setup.step2': '2. Check folders',
    'setup.locations': 'Locations',
    'setup.untouched': 'Your game and saves stay untouched. {storage}',
    'setup.storage': 'Change storage',
    'setup.folder': 'Host folder',
    'setup.folder.prepared': 'Prepared host',
    'setup.folder.prepared.about': 'Updating the original does not update this copy. Use Browse if you moved the original folder.',
    'setup.folder.vodka': 'Select the folder containing vodka.exe or vodka-continued.exe.',
    'setup.folder.larp': 'Select the LarpCity folder: the one that contains bin, not bin itself.',
    'setup.folder.port': 'Select the folder of your port: the one with its launcher in it.',
    'setup.folder.other': 'Select your {host} folder.',
    'setup.limit': 'Search limit reached. Use Browse for another folder.',
    'setup.limit.first': 'More locations may be available. Select Detect for a deeper search.',
    'setup.game_folder': 'Game folder',
    'setup.game_folder.about': 'Select the folder containing game_scarlett_master.exe.',
    'setup.open.host': 'Open host folder',
    'setup.open.prepared': 'Open prepared copy',
    'setup.open.logs': 'Open session logs',
    'setup.open.backups': 'Open settings backups',
    'setup.more': 'More options',
    'setup.found.none': 'Not chosen yet.',
    'setup.found.checking': 'Checking…',
    'setup.found.use': 'Use {path}',
    'setup.found.version': 'version {version} ({source})',
    'setup.found.unknown': 'version unknown',
    'setup.found.present': '{file} present',
    'setup.found.missing': '{file} missing',
    'setup.port.get': 'Get {host}',
    'setup.port.opened': 'Opened the {host} release page',
    'setup.port.wrong': 'Detected {port}. {why} ',
    'setup.port.holds': 'This folder holds {port}. ',
    'setup.port.use': 'Use {host}',
    'setup.port.set': 'Host set to {host}',
    'setup.gpu.unknown': 'Not detected',
    'setup.gpu.rdna_ok': '{gpu} · VODKA RDNA is the right build for AMD Radeon',
    'setup.gpu.rdna_wrong': '{gpu} · VODKA RDNA is for AMD Radeon. ',
    'setup.gpu.rtx_ok': '{gpu} · meets VODKA’s NVIDIA RTX requirement',
    'setup.gpu.rtx_wrong': '{gpu} · VODKA needs an NVIDIA RTX card',
    'setup.gpu.amd': '{gpu} · VODKA does not run on AMD Radeon. Use VODKA RDNA, the AMD build. ',
    'setup.gpu.other': '{gpu} · VODKA needs NVIDIA RTX',
    'setup.gpu.larp': '{gpu} · DLSS and Reflex need NVIDIA',
    'setup.rdna.wrong': 'This folder is VODKA for NVIDIA, not VODKA RDNA. ',
    'setup.rdna.wrong.text': 'Choose the folder where you extracted vodka-rdna-win64.zip (vodka.exe with play.ps1 or the vodka-rdna README beside it), or pick VODKA (NVIDIA RTX) above if this is the one you want.',
    'setup.rdna.get': 'Get VODKA RDNA',
    'setup.rdna.opened': 'Opened the VODKA RDNA releases',
    'setup.rdna': 'VODKA RDNA (AMD Radeon). ',
    'setup.rdna.text': 'Load your save in VODKA RDNA once. Close it, then choose Prepare for multiplayer. No ZIP needed. ',
    'setup.save': 'Save',
    'setup.save.start': 'Starting save',
    'setup.save.about': 'Skip ahead in the story. Your save is backed up first.',
    'setup.save.working': 'Downloading and installing…',
    'setup.save.keep': 'Keep mine',
    'setup.save.go_back': 'Use Restore to go back to your own save.',
    'setup.save.title': 'Start from {save}?',
    'setup.save.text': 'Your current save is backed up first. Downloads {size}.',
    'setup.save.use': 'Use {save}',
    'setup.save.done': 'Starting save: {save}',
    'setup.save.restore': 'Restore mine',
    'setup.save.restore.title': 'Restore your save?',
    'setup.save.restore.text': 'Puts back the save from {when}.',
    'setup.save.restore.last': 'your last backup',
    'setup.save.restore.ok': 'Restore',
    'setup.save.restored': 'Your save is back',
    'setup.content': 'Online content',
    'setup.content.about': 'SixM checks your multiplayer files at launch.',
    'setup.content.repair': 'Repair',
    'setup.content.back': 'Roll back',
    'setup.content.remove': 'Remove Online content',
    'setup.content.remove.title': 'Remove SixM Online content?',
    'setup.content.remove.text': 'Your saved game and host stay in place. Choose Repair to play Online again.',
    'setup.content.working': 'Updating content…',
    'setup.zip.vodka': 'vodka-win64.zip of your VODKA version',
    'setup.zip.amd': 'larp-amd release ZIP',
    'setup.zip.larp': 'LarpCity FULL release ZIP',
    'setup.zip.optional': 'Optional: {zip}',
    'setup.zip.label': '{host} release ZIP',
    'setup.zip.use': 'Use a release ZIP for repair',
    'setup.now.working': 'Preparing your multiplayer copy…',
    'setup.now.checking': 'Checking your folders…',
    'setup.now.unreachable': 'A folder does not answer. See below.',
    'setup.now.host': 'Choose your {host} folder above.',
    'setup.now.game': 'Choose your game folder above.',
    'setup.now.ready': 'Ready to set up.',
    'setup.step3': '3. Prepare',
    'setup.preparing': 'Preparing…',
    'setup.retry': 'Retry setup',

    // Sentences from the launcher (C++), Prepare (prepare.said) and the join controller (play.said.step, .end, .start), word for word.
    // error.<code>: tools/diagnostics/errors.json of SixM, title and first fix.
    'mods.said.policy.standard': 'Standard',
    'mods.said.policy.approved': 'Approved extensions',
    'mods.said.policy.freeroam': 'Modded freeroam',
    'mods.said.policy.custom': 'Custom rules',
    'mods.said.policy.developer': 'Developer testing',
    'mods.said.policy.version': 'The server supplied an unsupported mod policy version.',
    'mods.said.policy.list': 'The server supplied an invalid package approval list.',
    'mods.said.empty': 'No extensions selected: every server accepts this preset.',
    'mods.said.refused': '{n} of {all} selected extension(s) are not permitted on this server.',
    'mods.said.all': 'Every selected extension is permitted by this server\'s advertised policy.',
    'mods.said.none': 'This server allows no client extensions.',
    'mods.said.silent': 'This server does not say it allows extensions, so none are assumed allowed.',
    'mods.said.undescribed': 'Undescribed packages (no sixm-mod.json) cannot match a server\'s list.',
    'mods.said.approved': 'Approved by the server ({mod}).',
    'mods.said.other_version': 'The server requires another version or SHA-256 digest for this package.',
    'mods.said.category': 'The server allows {category} extensions.',
    'mods.said.local': 'The server has not approved this local settings package or its category.',
    'mods.said.exact': 'The server must approve this package\'s exact ID, version and SHA-256 digest.',

    'play.said.setup_busy': 'Wait for installation setup to finish before joining.',
    'play.said.setup_running': 'Wait for installation setup to finish.',
    'play.said.moving': 'Wait until SixM has moved your prepared copies.',
    'play.said.busy': 'Disconnect or cancel the current join before starting another.',
    'play.said.busy_connected': 'Already connected or connecting. Disconnect first.',
    'play.said.whiplash': 'Whiplash cannot join SixM servers yet: it has no mod or plug-in interface for the SixM extension. Select a Larp installation in Settings.',
    'play.said.host': 'Select a LarpCity or VODKA installation in Installations to join freeroam.',
    'play.said.host.offline': 'Select a LarpCity or VODKA installation in Installations.',
    'play.said.requirements': 'The selected installation does not meet this server\'s requirements.',
    'play.said.prepare': 'Prepare this installation first: Installations > Prepare for multiplayer.',
    'play.said.staged': 'Choose the staged Larp folder for this development profile.',
    'play.said.game': 'Choose the game directory containing the supported game executable.',
    'play.said.setup_required': 'In Game installation, choose Prepare for multiplayer to set up this installation.',
    'play.said.ipv4': 'The private development runtime requires a numeric IPv4 server address.',
    'play.said.profile': 'The development profile requires its matching A or B installation and 127.0.0.1.',
    'play.said.sign_in': 'Sign in and verify your SixM account to join this server.',
    'play.said.username': 'Choose a unique public username in Account before joining.',
    'play.said.https': 'Remote freeroam joins require an HTTPS account service.',
    'play.said.key': 'Add the server using its owner\'s TLS key or select it from a trusted HTTPS directory.',
    'play.said.content_changed': 'Server content changed. Refresh and join again.',
    'play.said.install_changed': 'Installation changed during the join. Select Join again.',
    'play.said.controller': 'Cannot validate the installed runtime controller.',
    'play.said.no_answer': 'The server did not answer a status query with its trusted TLS key. Verify its address, port and key.',
    'play.said.removed': 'The selected server was removed.',
    'play.said.protocol': 'This private alpha requires SixM server protocol 1.2.',
    'play.said.update': 'Update required: this server needs SixM {version} or newer. Restart SixM to update.',
    'play.said.admission': 'The server does not advertise compatible key-bound SixM account admission.',
    'play.said.offline.package': 'Playing offline needs the packaged SixM runtime.',
    'play.said.offline.busy': 'The game is already starting or online.',
    'play.said.offline.failed': 'The game could not be started.',
    'play.said.no_server': 'no such server',
    'play.said.sample': 'This is a sample listing: there is no server behind it.',
    'play.said.untrusted': 'This listing has no trusted connection details. Ask the owner for the address, port and TLS key.',
    'play.said.client': 'sixm-client.exe was not found.',
    'play.said.client.set': 'sixm-client.exe was not found. Set the SixM folder in Settings (it contains client\\sixm-client.exe).',
    'play.said.client.old': 'This sixm-client.exe can only join servers on this PC (it has no --host option). Point Settings at a newer SixM build.',
    'play.said.secure': 'Could not set up a secure connection to this server: {reason}',
    'play.said.account.offline': 'SixM could not reach the account service. Check your connection and click Join again.',
    'play.said.account.session': 'The runtime requested admission without a verified server and current account session.',
    'play.said.account.refused': 'Account admission failed. Sign in again and retry.',
    'play.said.pipe': 'The runtime closed its private sign-in pipe.',
    'play.said.runtime': 'Runtime join failed.',
    'play.said.runtime.stopped': 'Runtime controller stopped (exit {code}). Check the packaged runtime and host configuration.',
    'play.said.client.stopped': 'The SixM client stopped (code {code}).',
    'play.said.refused': 'Login refused: {reason}',
    'play.said.pass.server': 'Your SixM account was not accepted: the sign-in pass did not match this server\'s address or key. If it is an older server, ask its owner to update it.',
    'play.said.pass.address': 'This server did not accept the sign-in pass for its address or key. If it is an older server, ask its owner to update it.',
    'play.said.pass.issuer': 'This server trusts another account service.',
    'play.said.pass.expired': 'Your sign-in pass was refused as expired. Check that this PC\'s clock is right, then join again.',
    'play.said.pass.used': 'Your sign-in pass was already used. Join again.',
    'play.said.key.changed': 'This server\'s security key has changed since you first joined. If its owner says they replaced it, choose Trust the new key; otherwise do not join.',
    'play.said.key.listed': 'This server\'s security key does not match the one the server directory lists. Do not join; tell the server\'s owner.',
    'play.said.unreachable': 'Could not reach the server, or it closed the connection ({reason}).',
    'play.said.cold': 'The host did not report a controllable character after cold startup. Check the game and retry.',
    'play.said.timeout': 'This join step timed out. Check the server and host, then retry.',
    'play.said.open_game': 'Select the installation for the open game in Settings, then choose Play Online again.',
    'play.said.choose_server': 'Choose a server in the launcher, then choose Play Online again.',
    'play.said.now.validating': 'Validating installation',
    'play.said.now.authenticating': 'Authenticating',
    'play.said.now.key': 'Contacting server and verifying its TLS key',
    'play.said.now.offline': 'Starting the game offline',
    'play.said.now.ready': 'Authenticating for the ready game',
    'play.said.now.retry': 'Connection interrupted. Retrying sign-in...',
    'play.said.now.client': 'Starting the SixM client',
    'play.said.now.signing_in': 'Signing in to {server}',
    'play.said.now.signing_in_again': 'Signing in again',
    'play.said.now.joining': 'Joining {server}',
    'play.said.now.connected': 'Connected to {server}',
    'play.said.now.leaving': 'Leaving {server}',
    'play.said.now.cancelled': 'Cancelled',
    'play.said.now.disconnected': 'Disconnected',
    'play.said.now.ended': 'Session ended',
    'play.said.now.reconnecting': 'Connection to {server} lost. Reconnecting in {s} s (try {n} of {all}). Leave stops it.',
    'play.said.files.unknown': 'SixM\'s own files could not be checked.',
    'play.said.files.missing': 'SixM\'s file {file} is missing. Antivirus software often removes or quarantines SixM\'s files: allow SixM in your antivirus (add the SixM folder as an exception), then choose Repair SixM.',
    'play.said.files.blocked': 'SixM\'s file {file} cannot be opened (another program, usually antivirus, is blocking it). Antivirus software often removes or quarantines SixM\'s files: allow SixM in your antivirus (add the SixM folder as an exception), then choose Repair SixM.',
    'play.said.files.changed': 'SixM\'s file {file} was changed. Antivirus software often removes or quarantines SixM\'s files: allow SixM in your antivirus (add the SixM folder as an exception), then choose Repair SixM.',
    'play.said.compat.admits': 'This server admits {hosts} installations only; the selected installation uses {host}.',
    'play.said.compat.headless': 'This server admits {hosts} installations only; this launcher joins with SixM\'s headless test client.',
    'play.said.compat.checked': 'Requires {what}. The server checks it when the test client joins.',
    'play.said.compat.vehicles': 'This server requires networked vehicles, which no supported host provides yet.',
    'play.said.compat.path': 'Requires {what}, which only the LarpCity and VODKA path provides today.',
    'play.said.compat.unknown': 'Requires {what}, which this launcher does not recognise. The server decides at Join.',
    'play.said.folder.checking': 'SixM is still checking this installation\'s folders. Try again in a moment.',
    'play.said.folder.host': 'SixM cannot reach the host folder. Check that its drive or network share is connected, then try again.',
    'play.said.folder.game': 'SixM cannot reach the game folder. Check that its drive or network share is connected, then try again.',

    'setup.said.badge.checking': 'Checking…',
    'setup.said.badge.setup': 'Not set up',
    'setup.said.badge.experimental': 'Experimental',
    'setup.said.badge.unsupported': 'Unsupported',
    'setup.said.badge.supported': 'Supported',
    'setup.said.badge.untested': 'Not tested yet',
    'setup.said.badge.prepare': 'Setup required',
    'setup.said.badge.recognised': 'Recognised',
    'setup.said.badge.unreachable': 'Folder not reachable',
    'setup.said.badge.missing': 'Missing dependencies',
    'setup.said.badge.unavailable': 'Multiplayer unavailable',
    'setup.said.checking': 'SixM is checking this installation\'s folders.',
    'setup.said.checking.folder': 'Checking this folder…',
    'setup.said.silent': 'This folder does not answer. Check that its drive or network share is connected, then press Validate.',
    'setup.said.unreadable': 'SixM could not read this folder.',
    'setup.said.missing': 'This folder does not exist.',
    'setup.said.no_program': 'No program found in this folder.',
    'setup.said.no_files': 'No {host} files found here.',
    'setup.said.no_game': 'No game package metadata (MicrosoftGame.config) in this folder.',
    'setup.said.choose.host': 'Choose the host folder.',
    'setup.said.choose.game': 'Choose the game folder.',
    'setup.said.choose.larp': 'Choose the Larp folder and the game folder.',
    'setup.said.choose.vodka': 'Choose the VODKA folder and the game folder.',
    'setup.said.choose.rdna': 'Choose your VODKA RDNA folder (the one with vodka.exe) and the game folder.',
    'setup.said.choose.amd': 'Choose the larp-amd folder and the game folder.',
    'setup.said.choose.lmb': 'Choose the Larp More Better folder and the game folder.',
    'setup.said.choose.port': 'Choose the folder of your port and the game folder.',
    'setup.said.not_there.host': 'The host was not found in its folder.',
    'setup.said.not_there.game': 'The game was not found in its folder.',
    'setup.said.not_there.exe': 'The game package names an executable that is not in the folder.',
    'setup.said.diagnostic': 'This diagnostic build does not launch the game.',
    'setup.said.diagnostic.join': 'This diagnostic launcher does not start the game. Use the packaged private alpha to join.',
    'setup.said.untested': 'SixM hasn\'t tested {host} yet: it should work; tell us if something breaks.',
    'setup.said.prepare': 'Run Prepare for multiplayer once for this installation.',
    'setup.said.prepare.vodka': 'Run Prepare for multiplayer once for this installation (from your VODKA folder; the ZIP only if SixM asks for it).',
    'setup.said.prepare.amd': 'Run Prepare for multiplayer once for this installation (from your larp-amd folder; the ZIP only if SixM asks for it).',
    'setup.said.prepare.lmb': 'Run Prepare for multiplayer once for this installation (from your Larp More Better folder; the ZIP only if SixM asks for it).',
    'setup.said.prepare.port': 'Run Prepare for multiplayer once for this installation (from your port\'s folder, no ZIP needed).',
    'setup.said.prepare.rdna': 'Press Prepare once for this installation (from your VODKA RDNA folder, no ZIP).',
    'setup.said.ready': '{host} is prepared for SixM.',
    'setup.said.ready.checked': '{host} is prepared for SixM. Join still checks the exact host, game and runtime files.',
    'setup.said.ready.experimental': '{host} is prepared for SixM (experimental: not yet verified in a live session).',
    'setup.said.vodka.amd': 'VODKA supports NVIDIA RTX cards only: on AMD Radeon, use VODKA RDNA.',
    'setup.said.vodka.rtx': 'VODKA supports NVIDIA RTX cards only.',
    'setup.said.rdna.amd': 'VODKA RDNA is made for AMD Radeon cards.',
    'setup.said.d3d12.rdna': 'VODKA RDNA\'s Direct3D 12 runtime is missing beside vodka.exe. Start VODKA RDNA once with its own launcher (vodka-launcher.exe): it installs the runtimes.',
    'setup.said.d3d12': 'The Direct3D 12 Agility SDK is missing beside vodka.exe. Install it with VODKA\'s own launcher (Runtimes) first.',
    'setup.said.whiplash': 'Whiplash has no supported extension-loading interface for the SixM runtime, so it cannot join.',
    'setup.said.not_assessed': 'SixM has not assessed this host.',
    'setup.said.note.whiplash': 'Whiplash is recognised. Multiplayer requires a supported extension loader.',
    'setup.said.note.amd': 'larp-amd 4.7 to 4.7.3 (iceboerg00): a LarpCity fork for AMD cards with an older mods loader. SixM prepares its own copy from your larp-amd ZIP, with ViceHook in its own folder so nothing loads twice; not yet verified in a live session.',
    'setup.said.note.vodka': 'Choose the folder containing vodka.exe. SixM makes a separate copy.',
    'setup.said.note.larp': 'LarpCity 1.3.1, 1.3.0 or the 1.4-rc.1 pre-release, for NVIDIA, AMD or Intel Arc (only 1.3.0 for NVIDIA is verified in a live session). Join checks the staged host, game and runtime versions.',
    'setup.said.note.name': 'Recognised by file name only.',
    'setup.said.note.unassessed': 'Not assessed by SixM. Recognised by file name only.',
    'setup.said.note.custom': 'A host SixM does not know. Its behaviour is unknown.',
    'setup.said.port.no_mods': 'SixM can\'t work with this {port} build, because it has no way to load mods; install {host} instead.',
    'setup.said.port.incomplete': '{port} is not complete in that folder. Install it again.',
    'setup.said.port.darner': 'Start Darner once with darner.exe and let it load the game (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.nerr': 'Start Nerr once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.lmb9': 'Start Larp More Better once with its own launcher and let it finish Native Setup (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.bogdy_deluxe': 'Start Victory Bogdy DELUXE once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.goldenhour': 'Start Golden Hour once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.hustler_amd': 'Start Hustler AMD once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.this': 'Start this port once with its own launcher until the game runs (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.larpsandwich': 'Start SETUP.cmd in the LarpSandwich folder, start the game once with LarpSandwich.exe (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.fidelity': 'Start SETUP.cmd in the Fidelity folder, start the game once with START.cmd (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.arcvi': 'Press Set up in Arc VI.exe and start the game once (it makes the PC program SixM needs), close it, then press Prepare again.',
    'setup.said.port.wingvin': 'SixM can\'t work with WingVIn, because WingVIn draws the game with Vulkan and SixM needs Direct3D 12; install {host} instead.',
    'setup.said.port.kittensx': 'SixM can\'t work with KittenSX, because KittenSX draws the game with Vulkan and SixM needs Direct3D 12; install {host} instead.',
    'setup.said.port.enginehook': 'SixM can\'t work with EngineHook, because it has no way to load SixM\'s game files; install {host} instead.',
    'setup.said.port.pinga': 'SixM can\'t start PINGA, because only PINGA\'s own launcher can set up its graphics driver; install {host} instead.',
    'setup.said.port.pengvin': 'SixM can\'t work with PengVIn, because PengVIn draws the game with Vulkan and SixM needs Direct3D 12; install {host} instead.',
    'setup.said.port.minixs': 'SixM can\'t start MiniXS, because MiniXS starts the game in its own way; install {host} instead.',
    'setup.said.port.whiplash': 'Whiplash has no way to load SixM\'s game files; install LarpCity 1.3.1 instead.',
    'setup.said.port.linux': 'SixM runs on Windows only, and this Linux build cannot load SixM\'s game files; on Windows, install LarpCity 1.3.1 instead.',
    'setup.said.check.host': 'Host folder',
    'setup.said.check.game': 'Game folder',
    'setup.said.check.multiplayer': 'Multiplayer',
    'setup.said.check.graphics': 'Graphics settings',
    'setup.said.check.runtime': 'Runtime package',
    'setup.said.check.card': 'Graphics card',
    'setup.said.check.found': 'Found {host}',
    'setup.said.check.package': 'Game package {version}',
    'setup.said.check.exe': 'The package names an executable that is missing.',
    'setup.said.check.writable': 'SixM can write this installation\'s graphics settings.',
    'setup.said.check.pinned': 'Every pinned runtime file matches this launcher.',
    'setup.said.check.differs': 'Runtime files differ from this launcher build.',
    'setup.said.check.no_card': 'Not detected',
    'setup.said.check.rdna_on_nvidia': '{gpu}: VODKA RDNA is made for AMD Radeon. On NVIDIA, use VODKA.',
    'setup.said.check.vodka_on_amd': '{gpu}: VODKA needs NVIDIA RTX. On AMD Radeon, use VODKA RDNA.',
    'setup.said.check.vodka_other': '{gpu}: VODKA needs NVIDIA RTX.',
    'setup.said.graphics.unread': 'SixM could not read this Larp version. Graphics settings are reviewed for LarpCity 1.3.x.',
    'setup.said.graphics.larp': 'SixM can\'t change the graphics of Larp {version} (only of 1.3.x). Change them in the game with F10.',
    'setup.said.graphics.vodka': 'SixM can\'t change the graphics of this port. Change them in the game with F10 or in the port\'s own launcher.',
    'setup.said.graphics.whiplash': 'Whiplash cannot join SixM servers, so SixM does not configure it.',
    'setup.said.graphics.none': 'SixM has no reviewed configuration interface for this host.',
    'setup.said.graphics.inspect': 'Cannot inspect the profile folder.',
    'setup.said.graphics.local': 'Graphics changes require local profile folders without links.',
    'setup.said.graphics.prepare': 'Prepare this installation first.',
    'setup.said.graphics.close': 'Close the game first.',
    'setup.said.hint.plain.game': 'Choose the folder with game_scarlett_master.exe.',
    'setup.said.hint.plain.vodka': 'Choose the folder with vodka.exe or vodka-continued.exe.',
    'setup.said.hint.plain.larp': 'Choose the folder that contains bin\\larp.exe.',
    'setup.said.hint.plain.port': 'Choose the folder of your port, the one with its launcher in it.',
    'setup.said.hint.deep': 'This is one folder too deep. Choose {folder}.',
    'setup.said.hint.further': 'The files are one step further in. Choose {folder}.',
    'setup.said.hint.many': 'This folder holds more than one copy. Choose {folder}.',
    'setup.said.hint.host': 'This is your host folder. The game folder is the one with game_scarlett_master.exe.',
    'setup.said.hint.game': 'This is the game folder. The host folder is {folder}.',
    'setup.said.hint.zip': 'Only the ZIP is here. Extract it (right-click > Extract All), then choose {folder}.',
    'setup.said.hint.own': 'This is SixM\'s own copy and it is incomplete. Choose the folder you unzipped your port into, then press Prepare again.',
    'setup.said.hint.source': 'This is the port\'s source code, it can\'t be started. Download the ready-made release (not the source) and choose its folder.',
    'setup.said.folder.game': 'the folder with game_scarlett_master.exe',
    'setup.said.folder.vodka': 'the folder with vodka.exe or vodka-continued.exe',
    'setup.said.folder.larp': 'the folder that contains bin\\larp.exe',
    'setup.said.folder.port': 'the folder of your port, the one with its launcher in it',
    'setup.said.do.host': 'Choose LarpCity or VODKA in an account launcher installation profile.',
    'setup.said.do.busy': 'Finish the current join or setup before preparing a profile.',
    'setup.said.do.unreachable': 'SixM cannot reach your host folder. Check that its drive or network share is connected, then try again.',
    'setup.said.do.close': 'Close the game first (also after Leave Online it stays open), then press Prepare again.',
    'setup.said.do.new': 'Create a new installation profile in Settings.',
    'setup.said.do.vodka': 'Choose your VODKA folder (the one with vodka.exe or vodka-continued.exe).',
    'setup.said.do.port': 'Choose the folder of your port.',
    'setup.said.do.larp': 'Choose the Larp folder containing your existing free-roam save.',
    'setup.said.do.own': 'That folder is part of SixM. Choose the folder of your own VODKA or LarpCity.',
    'setup.said.do.zip.vodka': 'Choose the official vodka-win64.zip of your VODKA version, or prepare without a ZIP from your VODKA folder.',
    'setup.said.do.zip.amd': 'Choose the official larp-amd-4.7.3.zip (or 4.7 to 4.7.2).',
    'setup.said.do.zip.larp': 'Choose the official LarpCity FULL release ZIP (1.3.1, 1.3.0 or 1.4-rc.1, for your graphics card).',
    'setup.said.do.content': 'Unknown content action.',
    'setup.said.do.game': 'Choose the supported game installation directory.',
    'setup.said.do.release': 'This release does not include verified first-run setup.',
    'setup.said.do.script': 'Cannot find the system script host.',
    'setup.said.done.removed': 'Online content removed.',
    'setup.said.done.restored': 'Restored Online content {version}.',
    'setup.said.done.verified': 'Verified Online content {version}.',
    'setup.said.stopped.save': 'The host is prepared, but SixM could not save the selected installation. Check your launcher profile permissions and retry.',
    'setup.said.stopped.time': 'Host setup was stopped after 10 minutes. Close other programs using the game or save folder, check free disk space, then retry.',
    'setup.said.stopped.check': 'The prepared copy did not pass SixM\'s own check. Choose Prepare for multiplayer again; if this repeats, send Diagnostics > Export to SixM.',
    'setup.said.stopped.wine': 'Wine has no working Windows PowerShell, so SixM could not prepare this installation. Install PowerShell 7 in this prefix as powershell.exe, then retry.',
    'setup.said.stopped.silent': 'Host setup stopped without giving a reason (Windows PowerShell exit code {code}). Security software may have stopped it: allow SixM, then retry, or send Diagnostics > Export to SixM.',
    'setup.said.stopped': 'Host setup stopped: {reason}',
    'setup.said.list.full': 'At most 32 installations.',
    'setup.said.list.none': 'No such installation.',
    'setup.said.list.profiles': 'At most 32 profiles.',
    'setup.said.list.profile': 'No such profile.',
    'setup.said.list.preset': 'No such graphics preset.',
    'setup.said.list.first': 'Select an installation first.',
    'setup.said.list.name': 'Give the profile a name.',
    'setup.said.list.busy': 'Wait for installation setup to finish before changing this profile.',
    'setup.said.list.missing': 'That folder does not exist.',
    'setup.said.list.missing_path': 'That folder does not exist: {path}',
    'setup.said.list.unreachable': 'SixM cannot reach that folder. Check that its drive or network share is connected: {path}',
    'setup.said.list.packaged': 'Use the packaged freeroam launcher for installation setup.',
    'setup.said.list.prepared': 'Select a prepared VODKA installation.',
    'setup.said.list.release': 'No such release.',
    'setup.said.list.browser': 'Windows could not open your browser.',
    'setup.said.list.no_port': 'No known GTA VI port was found in this folder.',
    'setup.said.list.detect': 'Could not finish detection. Use Browse to choose the folder.',
    'setup.said.save.chapter': 'Chapter {n}',
    'setup.said.save.missions': 'Missions {range} done',
    'setup.said.save.busy': 'A save is already being changed.',
    'setup.said.save.no_backup': 'There is no backup to restore.',
    'setup.said.save.choose': 'Choose a chapter.',
    'setup.said.save.restore': 'Could not restore your save: {reason}.',
    'setup.said.save.set': 'Could not set the starting save: {reason}.',
    'setup.said.save.http': 'the download failed (HTTP {code})',
    'setup.said.save.differs': 'the download did not match SixM\'s copy',
    'setup.said.save.extra': 'the save contains a file SixM does not expect',
    'setup.said.save.incomplete': 'the save is incomplete',
    'setup.said.save.folder': 'could not make a backup folder',
    'setup.said.save.backup': 'could not back up your save',
    'setup.said.save.write': 'could not write the save',
    'setup.said.save.empty': 'the backup has no save',
    'setup.said.save.copy': 'could not copy the backup',
    'setup.said.save.place': 'could not put the backup in place',
    'setup.said.source.file': 'file version',
    'setup.said.source.build': 'build ID',
    'setup.said.source.folder': 'folder name',
    'setup.said.source.sixm': 'SixM preparation',

    'play.said.step.shaders': 'Waiting for a playable character ({min} min elapsed). The first launch can spend 30-45 minutes preparing shaders.',
    'play.said.step.port': 'SixM can\'t get into this port version: the game runs, but SixM\'s part of it does not. Close the game and choose another port in Installations, for example Vodka Continued or LarpCity.',
    'play.said.step.walking': 'If you can already walk around in the game, SixM can\'t get into this port version: choose another port in Installations.',
    'play.said.step.walk': 'Return to the game and walk to the marked spawn. Joining continues automatically when you reach it.',
    'play.said.step.sign_in': 'Signing into the server.',
    'play.said.step.character': 'Preparing the server character.',
    'play.said.step.world': 'Synchronising the shared world.',
    'play.said.step.spawn': 'Applying the authenticated server spawn.',
    'play.said.step.connected': 'Connected to the shared world.',
    'play.said.step.left': 'You left SixM Online. The game stays open; Join again to go back online.',
    'play.said.step.host': 'Checking the selected host profile.',
    'play.said.step.back': 'Going back online with the game that is already open.',
    'play.said.step.start': 'Starting the selected {host} profile.',
    'play.said.step.offline': 'The game is running offline. Press Join to go online with it.',
    'play.said.step.wait': 'Waiting for a controllable character in the selected host.',
    'play.said.step.admission': 'Authenticating with the selected server.',
    'play.said.step.connect': 'Connecting to the selected server using pinned TLS.',
    'play.said.step.disconnect': 'Disconnecting from the server.',
    'play.said.end.session': 'The server ended the session: {why}. See {path}.',
    'play.said.end.stays': '{why}. The game stays open; press Join to reconnect',
    'play.said.end.version': 'this game client version is not supported by the server',
    'play.said.end.version.text': 'this game client version is not supported by the server ({text})',
    'play.said.end.capability': 'the server requires a capability this client does not have',
    'play.said.end.capability.text': 'the server requires a capability this client does not have ({text})',
    'play.said.end.marker': 'you did not reach the spawn marker in time (last {m} m away). Go straight to the marker, get out of any vehicle and stand on it',
    'play.said.end.silent': 'your game stopped reporting to SixM for too long (a long pause, loading screen or crash)',
    'play.said.end.full': 'the server is full',
    'play.said.end.full.text': 'the server is full ({text})',
    'play.said.end.removed': 'you were removed from the server',
    'play.said.end.removed.text': 'you were removed from the server ({text})',
    'play.said.end.kicked': 'Kicked by {name}',
    'play.said.end.restart': 'the server is restarting',
    'play.said.end.secure': 'the server requires a secure connection',
    'play.said.end.code': 'the server refused the session (code {code})',
    'play.said.end.game': 'Game exited while {phase} ({code}). Open the game again to reconnect. See {path}.',
    'play.said.end.save': 'Signed in, but your save loaded outside the server spawn area. Use a free-roam save within 2 m of the server spawn and within 0.25 m of its elevation, then rejoin.',
    'play.said.end.walk': 'Spawn was not reached. In free roam, walk to the marked point on the same level before the join timer ends.',
    'play.said.end.position': 'SixM could not confirm your spawn position. The game stays open; return to free roam and press Join again. See {path}.',
    'play.said.end.lucia': 'The character in this save cannot be shown to other players yet. Load a free-roam save as Lucia or Jason, then press Join.',
    'play.said.end.login': 'The server refused the account login.',
    'play.said.end.login.why': 'The server refused the account login: {why}',
    'play.said.end.login.inactive': 'your sign-in is no longer active (you signed out, it expired or the account is suspended). Sign out and in again in the launcher, then join.',
    'play.said.end.login.key': 'your sign-in was made for a different server key. Refresh the server list and join again; if it keeps happening, the server\'s owner should check its TLS key.',
    'play.said.end.login.record': 'Invalid launcher login record.',
    'play.said.end.login.signing': 'This server could not check your SixM account: it does not have the account service\'s signing key yet. Try again in a minute; if it keeps happening, tell the server\'s owner.',
    'play.said.end.login.clock': 'The server refused your sign-in as expired or not yet valid: the clock on this PC or on the server is wrong. Check this PC\'s clock and join again; if it happens on one server only, tell its owner.',
    'play.said.end.character': 'SixM Online could not load your character. Try joining again. If it happens again, contact support.',
    'play.said.start.damaged': 'SixM\'s own files are damaged. Reinstall SixM, then retry.',
    'play.said.start.damaged.file': 'SixM\'s own files are damaged ({file}). Reinstall SixM, then retry.',
    'play.said.start.other': 'The selected installation holds another host. Prepare it again.',
    'play.said.start.build': 'The selected game host differs from the reviewed build. Prepare this installation again.',
    'play.said.start.game': 'The host profile points to a different game installation.',
    'play.said.start.open': 'This profile already has an open game. Close it or choose another profile before joining.',
    'play.said.start.failed': 'Game startup failed. See {path}.',
    'play.said.start.failed.why': 'Game startup failed: {why} See {path}.',
    'play.said.start.failed.drive': 'Game startup failed: Windows reports a fault on drive {drive}. Check the drive or copy the game to another one. See {path}.',
    'play.said.start.failed.check': 'Game startup failed (the game\'s starter could not be checked). See {path}.',
    'play.said.start.taken': 'Another application started this profile during Join.',
    'play.said.start.previous': 'SixM was updated while the game was open, and the game still runs the previous SixM ({file}). Close the game, then press Join: SixM starts it with this version.',
    'play.said.start.copy': 'SixM\'s {file} in its copy of the game is missing or differs from this release. Antivirus software may have removed or changed it: allow SixM in your antivirus, then press Join again (or Prepare for multiplayer).',
    'play.said.start.close': 'Play offline starts the game itself; close the open game first.',
    'play.joined.toast': 'Joined {server} in {ms} ms',
    'play.not_joined': 'Could not join the server',

    'prepare.said.drive': 'Pick a folder on a local drive (like C:\\), not a network or cloud folder.',
    'prepare.said.redirected': 'Redirected paths are unsupported: {path} ({what} is in a linked or cloud folder). {why} Then press Prepare again.',
    'prepare.said.damaged': 'SixM\'s own setup files are damaged ({what}). Reinstall SixM, then retry.',
    'prepare.said.d3d12.restore': 'Could not restore the Direct3D 12 runtime from Microsoft. Check your connection to api.nuget.org or install Agility SDK 1.620.2 in VODKA, then retry.',
    'prepare.said.d3d12.missing': '{host} is missing its Direct3D 12 runtime. Install the matching runtime in {same}, then retry.',
    'prepare.said.d3d12.other': 'The Direct3D 12 runtime beside vodka.exe is not the one VODKA installs (Agility SDK 1.620.2). Reinstall it with VODKA\'s own launcher (Runtimes), then prepare again.',
    'prepare.said.d3d12.check': 'Direct3D 12 runtime verification failed. Prepare again.',
    'prepare.said.file.redirected': 'Redirected file in your {host} folder: {file}',
    'prepare.said.file.name': 'SixM can\'t copy a file with this name from your {host} folder: {file}',
    'prepare.said.file.long': 'A file\'s path is too long for Windows ({n} characters): {file}. If you put that folder there yourself, move it out. Otherwise choose a short folder such as C:\\SixM with Installations > Change storage. Then press Prepare again.',
    'prepare.said.shaders.none': 'Your {host} folder has no replacement shaders yet (no shader-replace folder). Start {same} once with its own launcher (it downloads them), close it, then press Prepare again.',
    'prepare.said.shaders': 'Your {host} folder has no replacement shaders yet. Start {same} once with its own launcher (it downloads them), close it, then press Prepare again.',
    'prepare.said.shaders.zip': 'That ZIP has no replacement shaders (shader-replace). Press Prepare without a ZIP so SixM copies them from your VODKA folder.',
    'prepare.said.amd.script': 'SixM can\'t start this larp-amd build: its {script} starts the game in a way SixM does not know. Install larp-amd amd-4.7 or later.',
    'prepare.said.amd.none': 'SixM can\'t start this larp-amd build: it has none of the start scripts SixM knows ({scripts}). Install larp-amd amd-4.7 or later.',
    'prepare.said.amd.none_fork': 'SixM can\'t start this larp-amd build: it has none of the start scripts SixM knows ({scripts}). Install another {host} release.',
    'prepare.said.dir': 'Unexpected preparation directory.',
    'prepare.said.dir.unknown': 'Unrecognised preparation directory; existing data was preserved.',
    'prepare.said.dir.redirected': 'Redirected preparation directory; existing data was preserved.',
    'prepare.said.save.none': 'No save found. Start the game once without SixM, load free roam, save, then retry.',
    'prepare.said.save.redirected': 'Redirected save data: {file}',
    'prepare.said.save.changed': 'Your save changed during setup. Close the game, then retry.',
    'prepare.said.save.host_why': 'No {host} save found. Not usable: {why}. Open {same} with its own launcher, load into the game and save once, close {again}, then press Prepare again. SixM looked in: {where}.',
    'prepare.said.save.host': 'No {host} save found. Open {same} with its own launcher, load into the game and save once, close {again}, then press Prepare again. SixM looked in: {where}.',
    'prepare.said.folder.used': 'SixM\'s isolated profile folder contains \'{file}\' ({path}). Choose a new empty profile folder. Leave your game and host files in place. No ZIP belongs in this folder.',
    'prepare.said.folder.now_used': 'The profile folder now contains \'{file}\'. Choose a new empty folder.',
    'prepare.said.folder.other': 'That folder belongs to another installation. Pick an empty folder.',
    'prepare.said.folder.drive': 'Choose a folder inside the drive for SixM\'s copy of the game.',
    'prepare.said.folder.own': 'That is SixM\'s own copy of the game. Choose your own game host folder (the one you play from without SixM), then press Prepare again.',
    'prepare.said.folder.outside': 'Pick a SixM folder outside your game and VODKA/LarpCity folders.',
    'prepare.said.copy.extra': 'An earlier setup left an extra file in SixM\'s copy ({file}).',
    'prepare.said.copy.differs': 'A file in SixM\'s copy differs from the reviewed release ({file}).',
    'prepare.said.copy.larp': 'The larp.exe in SixM\'s copy is not the published build of this release.',
    'prepare.said.copy.vodka': 'The vodka.exe in SixM\'s copy is not the build of this release.',
    'prepare.said.copy.d3d12': 'SixM\'s VODKA copy has no Direct3D 12 runtime.',
    'prepare.said.copy.user': 'A Larp\\user.ps1 or user.env in SixM\'s copy would change every start.',
    'prepare.said.copy.game': 'SixM\'s copy points at another game folder.',
    'prepare.said.copy.modules': 'SixM\'s modules in its copy are not this release\'s.',
    'prepare.said.copy.mods': 'An earlier setup left extra mods in SixM\'s copy.',
    'prepare.said.copy.incomplete': 'SixM\'s copy of the game is incomplete.',
    'prepare.said.copy.incomplete_do': 'SixM\'s copy of the game is incomplete. Remove this installation in the launcher, add it again and press Prepare.',
    'prepare.said.copy.redirected': 'SixM\'s copy of the game has a redirected file or folder in it, so SixM leaves it as it is. Remove this installation in the launcher, add it again and press Prepare.',
    'prepare.said.copy.in_use': 'SixM\'s copy of the game is in use (the game, a SixM session or a window open in it). Close it, then press Prepare again.',
    'prepare.said.copy.place': 'SixM could not move its finished copy of the game into place ({why}). Security software may still be scanning it: wait a minute, then press Prepare again; SixM keeps the copy and uses it.',
    'prepare.said.copy.rebuilt': 'SixM could not move its rebuilt copy of the game into place ({why}); the old copy is back. Security software may still be scanning it: wait a minute, then press Prepare again.',
    'prepare.said.copy.kept': 'SixM prepared your profile. It kept files that could not be moved in {path}. Close any open files and press Prepare again.',
    'prepare.said.close': 'Close the game, then retry.',
    'prepare.said.running': 'Setup is already running. Wait for it to finish, then retry.',
    'prepare.said.version': 'This game version is not supported. SixM needs game version 1.0.2.1.',
    'prepare.said.release.pin': 'Missing content release pin for {name}',
    'prepare.said.release.host': 'The release has no {host} host profile.',
    'prepare.said.release.package': 'The release lists no {host} package to prepare.',
    'prepare.said.fork': '{fork} is prepared as VODKA (-HostId vodka).',
    'prepare.said.zip.other': 'That ZIP is {zip}, but your folder is {host}. Press Prepare without a ZIP, and SixM copies it from that folder.',
    'prepare.said.zip.other_pick': 'That ZIP is {zip}, but your folder is {host}. Press Prepare without a ZIP, and SixM copies it from that folder (or pick {names}).',
    'prepare.said.zip.chose_rdna': 'You chose VODKA RDNA (AMD Radeon): press Prepare without a ZIP, and SixM copies it from that folder.',
    'prepare.said.zip.chose_rdna_pick': 'You chose VODKA RDNA (AMD Radeon): press Prepare without a ZIP, and SixM copies it from that folder (or pick {names}).',
    'prepare.said.zip.folder': 'Your folder is {host}: press Prepare without a ZIP, and SixM copies it from that folder.',
    'prepare.said.zip.folder_pick': 'Your folder is {host}: press Prepare without a ZIP, and SixM copies it from that folder (or pick {names}).',
    'prepare.said.port.no_mods': 'SixM can\'t work with this {port} build, because it has no way to load mods. Install Vodka Continued or LarpCity instead.',
    'prepare.said.port.other': 'That folder is {port}, not LarpCity. Choose Another port for this installation, then press Prepare again.',
    'prepare.said.port.lmb9': 'That folder is Larp More Better 0.9 or later. Choose Another port for this installation, then press Prepare again.',
    'prepare.said.port.changed': 'A file in your {host} folder changed while SixM copied it ({file}). Close {same} and its launcher, then press Prepare again.',
    'prepare.said.zip.not_yours': 'That ZIP is not VODKA {version}. Your VODKA folder is {same}: pick vodka-win64.zip from VODKA\'s v{again} release, or press Prepare without a ZIP.',
    'prepare.said.zip.wrong': 'That ZIP is not the right release. Pick the official release ZIP of your host.',
    'prepare.said.zip.not_vodka': 'That ZIP is not a VODKA release (no vodka.exe at its top). Press Prepare without a ZIP to use your VODKA folder.',
    'prepare.said.zip.no_id': 'The vodka.exe in that ZIP has no VODKA release build ID, so SixM cannot tell which VODKA it is. Use an official release.',
    'prepare.said.build.vodka': 'SixM can\'t run this VODKA build. Check %site%/docs/player-alpha for supported versions.',
    'prepare.said.build.id': 'SixM can\'t run VODKA build {id}: it is listed as not working with SixM. Install another VODKA release.',
    'prepare.said.build.host': 'SixM can\'t run this {host} build: it is listed as not working with SixM. Install another {same} release.',
    'prepare.said.host.not': 'That is not a {host} folder ({file} is missing). Pick the folder you installed {same} in.',
    'prepare.said.host.lmb9': 'SixM doesn\'t work with Larp More Better 0.9 yet. Install Larp More Better 0.8.1 in its own folder, start it once, then choose that folder.',
    'prepare.said.host.lmb': 'That folder is Larp More Better, not LarpCity. Choose Larp More Better for this installation, then press Prepare again.',
    'prepare.said.host.addon': 'This is a repackaged LarpCity that only starts from its own folder. Install an original LarpCity release or VODKA, then choose its folder.',
    'prepare.said.host.amd': 'That is not a larp-amd folder. Pick the folder that has launcher.cmd in it.',
    'prepare.said.host.larp': 'That is not a supported LarpCity folder. Pick the folder that has bin\\larp.exe in it.',
    'prepare.said.host.vodka': 'That is not a {host} folder. Pick the folder that has vodka.exe in it.',
    'prepare.said.file.unofficial': 'A file in your {host} folder is not the official {version} one ({file}). Install {same} again from its official release, start it once with its own launcher, then press Prepare again.',
    'prepare.said.file.unofficial_zip': 'A file in your {host} folder is not the official {version} one ({file}). Pick the official release ZIP instead.',
    'prepare.said.silent': 'Host setup stopped without saying why.',

    'error.SIXM-AUTH-1001': 'Sign-in required',
    'error.SIXM-AUTH-1001.fix': 'Sign in to the launcher, then press Join again.',
    'error.SIXM-AUTH-1002': 'The server refused your sign-in',
    'error.SIXM-AUTH-1002.fix': 'Sign out and sign in again, then rejoin.',
    'error.SIXM-AUTH-1003': 'Account admission timed out',
    'error.SIXM-AUTH-1003.fix': 'Check your internet connection and press Join again.',
    'error.SIXM-AUTH-1004': 'Too many sign-in attempts',
    'error.SIXM-AUTH-1004.fix': 'Wait a minute, then press Join once.',
    'error.SIXM-AUTH-1005': 'Your sign-in did not reach the game',
    'error.SIXM-AUTH-1005.fix': 'Update SixM to the latest version, then press Join again. Your game stays open.',
    'error.SIXM-AUTH-1006': 'The server could not check your account',
    'error.SIXM-AUTH-1006.fix': 'Your account is fine. Tell the server\'s owner: sixm doctor (or doctor.ps1) on the server shows the failing account check, and its log shows login_refused with the reason.',
    'error.SIXM-AUTH-1007': 'Sign-in refused as expired',
    'error.SIXM-AUTH-1007.fix': 'Turn on automatic time in Windows settings, then join again.',
    'error.SIXM-UPDATE-1001': 'Online content could not be prepared',
    'error.SIXM-UPDATE-1001.fix': 'Press Join again: SixM repairs its content automatically.',
    'error.SIXM-UPDATE-1002': 'Online content was removed or rolled back',
    'error.SIXM-UPDATE-1002.fix': 'Open the installation and select Prepare, or Repair Online content when it is already prepared.',
    'error.SIXM-UPDATE-1003': 'Update required',
    'error.SIXM-UPDATE-1003.fix': 'Choose Restart to update in the launcher (or close SixM and open it again): it installs the update.',
    'error.SIXM-NET-1001': 'Connection to the server was lost',
    'error.SIXM-NET-1001.fix': 'The game stays open. Press Join to reconnect.',
    'error.SIXM-NET-1002': 'The server ended the session',
    'error.SIXM-NET-1002.fix': 'Read the reason shown with this error.',
    'error.SIXM-NET-1003': 'Unable to connect to the selected server',
    'error.SIXM-NET-1003.fix': 'Check your internet connection and whether the server is online.',
    'error.SIXM-NET-1004': 'The server is restarting',
    'error.SIXM-NET-1004.fix': 'Wait a minute, then press Join.',
    'error.SIXM-INSTALL-1001': 'SixM files are damaged or incomplete',
    'error.SIXM-INSTALL-1001.fix': 'Extract the SixM package again into a new folder.',
    'error.SIXM-INSTALL-1002': 'Unexpected files in the game setup',
    'error.SIXM-INSTALL-1002.fix': 'Choose Prepare for multiplayer again in the launcher\'s Game installation page.',
    'error.SIXM-INSTALL-1003': 'The game setup points to another game installation',
    'error.SIXM-INSTALL-1003.fix': 'Select the game folder again in Game installation and prepare it.',
    'error.SIXM-GAME-1001': 'Unsupported game or host build',
    'error.SIXM-GAME-1001.fix': 'Use the supported game build and Larp 1.3.0 listed in the launcher.',
    'error.SIXM-GAME-1002': 'The game did not start',
    'error.SIXM-GAME-1002.fix': 'Close any open game window and try again.',
    'error.SIXM-GAME-1003': 'A game is already open',
    'error.SIXM-GAME-1003.fix': 'Close the open game, or press Join to go online with the game SixM started.',
    'error.SIXM-GAME-1004': 'The game closed during the session',
    'error.SIXM-GAME-1004.fix': 'Start the game again from the launcher.',
    'error.SIXM-SPAWN-1001': 'Your character could not be placed',
    'error.SIXM-SPAWN-1001.fix': 'Close the pause menu while joining.',
    'error.SIXM-SPAWN-1002': 'Timed out waiting for your character',
    'error.SIXM-SPAWN-1002.fix': 'Wait until you can walk around, then press Join.',
    'error.SIXM-SPAWN-1003': 'This character cannot join online yet',
    'error.SIXM-SPAWN-1003.fix': 'Load a free-roam save where you play as Lucia or Jason, then press Join. Your game stays open.',
    'error.SIXM-UI-1001': 'Native Online menu unavailable',
    'error.SIXM-UI-1001.fix': 'Remove other game mods from the game\'s mods folder.',
    'error.SIXM-UI-1003': 'A page could not open in the game',
    'error.SIXM-UI-1003.fix': 'Update SixM if the launcher offers it, then join again and open the page once more.',
    'error.SIXM-UI-1002': 'Native Online menu does not match this game version',
    'error.SIXM-UI-1002.fix': 'Verify the game files in your game library, then select Repair Online content.',
    'error.SIXM-MOD-1001': 'A required mod opt-in is missing',
    'error.SIXM-MOD-1001.fix': 'Enable the server\'s approved mods in the launcher, then rejoin.',
    'error.SIXM-SRV-1001': 'Server data directory is not configured',
    'error.SIXM-SRV-1001.fix': 'Start the server with --data pointing at a private folder it can write.',
    'error.SIXM-SRV-1002': 'Server authentication is misconfigured',
    'error.SIXM-SRV-1002.fix': 'Set the authentication mode in gameplay.toml as described in the server guide.',
    'error.SIXM-SEC-1001': 'Launcher identity check failed',
    'error.SIXM-SEC-1001.fix': 'Close other launchers and SixM tools, then try again.',
    'error.SIXM-DEV-1001': 'Developer diagnostics are not set up',
    'error.SIXM-DEV-1001.fix': 'Players: start the game from the launcher Join button instead.',
    'error.SIXM-GEN-1000': 'Unexpected error',
    'error.SIXM-GEN-1000.fix': 'Copy the error details and generate a support bundle from Diagnostics.',
  },
  // Spanish. MACHINE WRITTEN: no Spanish speaker has checked it. What stays English on screen keeps its English name here.
  es: {
    'nav.home': 'Jugar',
    'nav.servers': 'Servidores',
    'nav.favourites': 'Servidores guardados',
    'nav.hosting': 'Crear un servidor',
    'nav.character': 'Personaje',
    'nav.installations': 'Instalaciones',
    'nav.graphics': 'Gráficos',
    'nav.controls': 'Controles',
    'nav.mods': 'Mods',
    'nav.performance': 'Rendimiento',
    'nav.diagnostics': 'Diagnósticos',
    'nav.account': 'Cuenta',
    'nav.developer': 'Desarrollo',
    'nav.settings': 'Ajustes',
    'nav.sign_in': 'Iniciar sesión',
    'nav.signing_in': 'Iniciando sesión…',
    'nav.offline': 'Sin conexión',
    'nav.sixm': 'Cuenta de SixM',

    'account.title': 'Cuenta',
    'account.none.title': 'Cuentas de SixM',
    'account.none.text': 'Las cuentas aún no están configuradas en este launcher. Puedes jugar en los servidores que no la piden.',
    'account.manage': 'Gestionar cuenta',
    'account.unverified': ' · sin verificar',
    'account.hover': 'Pasa el ratón por encima para verlo',
    'account.profile': 'Perfil',
    'account.username': 'Nombre público',
    'account.username.choose': 'Elige un nombre único para jugar en línea.',
    'account.username.about': 'Es el nombre que ven los demás jugadores. Debe ser único.',
    'account.username.saved': 'Nombre guardado',
    'account.save': 'Guardar',
    'account.id': 'ID de jugador',
    'account.id.about': 'Tu ID permanente de SixM. No cambia nunca, aunque cambies de nombre.',
    'account.id.copied': 'ID de jugador copiado',
    'account.copy': 'Copiar',
    'account.avatar': 'Avatar',
    'account.avatar.about': 'Elígelo en el sitio web; aparece aquí y en todas las páginas de SixM.',
    'account.since': 'Miembro desde',
    'account.servers': 'Servidores',
    'account.servers.about': 'Los servidores que admiten cuentas de SixM inician tu sesión al entrar, con un pase de corta duración que solo sirve en ese servidor. Tu contraseña nunca se envía a un servidor.',
    'account.session': 'Sesión',
    'account.devices': 'Dispositivos',
    'account.devices.about': 'La página de tu cuenta muestra cada navegador y launcher con la sesión iniciada y permite cerrarla en cualquiera de ellos.',
    'account.devices.see': 'Ver dispositivos',
    'account.sign_out': 'Cerrar sesión',
    'account.sign_out.about': 'Cierra la sesión de esta cuenta en este launcher y la quita de este PC. Las demás cuentas guardadas se quedan.',
    'account.signed_out': 'Sesión cerrada',
    'account.switch': 'Cambiar de cuenta',
    'account.switch.to': 'Cambiar',
    'account.switched': 'Ahora usas {name}',
    'account.add': 'Añadir otra cuenta',
    'account.said.full': 'Hay cinco cuentas guardadas en este PC. Quita una para añadir otra.',
    'account.add.about': 'Inicia sesión con otra cuenta de SixM. La sesión de esta sigue abierta y puedes volver a ella sin contraseña.',
    'account.add.button': 'Añadir cuenta',
    'account.saved.unnamed': 'Cuenta de SixM',
    'account.saved.that': 'esa cuenta',
    'account.saved.id': 'ID {id}',
    'account.saved.current': 'ID {id} · sesión iniciada',
    'account.saved.expired': 'ID {id} · sesión cerrada, inicia sesión de nuevo',
    'account.saved.in_use': 'En uso',
    'account.saved.sign_in': 'Iniciar sesión',
    'account.saved.remove': 'Quitar de este PC',
    'account.saved.remove.about': 'Olvida esta cuenta en este PC y cierra aquí su sesión; la cuenta sigue existiendo.',
    'account.saved.removed': 'Cuenta quitada de este PC',
    'account.saved.title': 'Cuentas en este PC',
    'account.browser.title': 'Termina en tu navegador',
    'account.browser.text': 'Hemos abierto el sitio web de SixM. Inicia sesión allí y elige {button}. Esta página se actualiza sola.',
    'account.browser.button': 'Sign in to the launcher',
    'account.browser.waiting': 'Esperando al navegador…',
    'account.browser.cancel': 'Cancelar',
    'account.browser.closed': '¿No se ha abierto el navegador? {copy}',
    'account.browser.copy': 'Copiar el enlace',
    'account.browser.copied': 'Enlace copiado: pégalo en tu navegador',
    'account.sign_in.title': 'Inicia sesión en SixM',
    'account.sign_in.again': 'Inicia sesión de nuevo como {name}',
    'account.sign_in.back': 'Volver a {name}',
    'account.sign_in.text': 'Inicia sesión en el sitio web de SixM desde tu navegador. El launcher nunca ve tu contraseña.',
    'account.sign_in.other': 'Inicia sesión en el sitio web de SixM con la otra cuenta. Si el sitio muestra tu cuenta actual, elige allí «Use another account».',
    'account.sign_in.ended': 'La sesión guardada de {name} ha caducado. Inicia sesión en el sitio web de SixM con esa cuenta.',
    'account.sign_in.button': 'Iniciar sesión en el navegador',
    'account.sign_in.opening': 'Abriendo el navegador…',
    'account.sign_in.new': '¿Aún no tienes cuenta? {create}',
    'account.sign_in.create': 'Crear una cuenta',
    'account.said.closed': 'Las cuentas aún no están abiertas.',
    'account.said.not_set_up': 'Las cuentas de SixM aún no están configuradas en este launcher.',
    'account.said.signed_out': 'Se ha cerrado tu sesión: desde el sitio web, por un cambio de contraseña o de correo, o porque se eliminó la cuenta. Inicia sesión de nuevo.',
    'account.said.interrupted': 'Conexión interrumpida. Se muestra tu último perfil verificado.',
    'account.said.unreachable': 'No se puede conectar con el servicio de cuentas de SixM: {reason}.',
    'account.said.rate_limited': 'Demasiados intentos. Espera un minuto y vuelve a intentarlo.',
    'account.said.refused': 'El correo y la contraseña no coinciden.',
    'account.said.name': 'Los nombres tienen de 3 a 24 letras, números, espacios, \'.\', \'_\' o \'-\'.',
    'account.said.http': 'El servicio de cuentas respondió HTTP {status}.',
    'account.said.cancelled': 'Se canceló el inicio de sesión en el navegador.',
    'account.said.timeout': 'El inicio de sesión en el navegador ha tardado demasiado. Vuelve a intentarlo.',
    'account.said.failed': 'No se pudo iniciar sesión con el navegador: {reason}.',
    'account.said.malformed': 'el navegador devolvió un código no válido',
    'account.said.no_code': 'Windows no pudo generar un código de inicio de sesión.',
    'account.said.no_listen': 'El launcher no pudo esperar la respuesta del navegador en 127.0.0.1.',
    'account.said.no_browser': 'Windows no pudo abrir tu navegador.',
    'account.said.no_sign_in': 'No se puede iniciar sesión con el navegador: {reason}.',
    'account.said.no_website': 'El sitio web de SixM no está disponible: {reason}.',
    'account.said.answered': 'el servicio de cuentas respondió HTTP {status}',
    'account.said.changed': 'el servicio de cuentas ha cambiado',
    'account.said.issuer': 'emisor de cuentas inesperado',
    'account.said.website': 'sitio web de cuentas inesperado',
    'account.said.none': 'este servicio de cuentas no tiene un sitio web para iniciar sesión',
    'account.said.unsafe': 'el servicio de cuentas indicó un sitio web no seguro',
    'account.said.insecure': 'el servicio de cuentas indicó un sitio web sin conexión segura',
    'account.said.pages': 'faltan las páginas web del servicio de cuentas',
    'account.said.not_reachable': 'no se puede conectar con el servicio de cuentas',
    'account.said.no_answer': 'el servicio de cuentas no respondió a tiempo',
    'account.said.not_found': 'no se encontró la dirección del servicio de cuentas',
    'account.said.request': 'falló la petición al servicio de cuentas (error de WinHTTP {code})',
    'account.said.cut': 'se interrumpió la respuesta del servicio de cuentas',
    'account.said.busy_prepare': 'Espera a que termine Prepare antes de cambiar de cuenta.',
    'account.said.busy_join': 'Estás entrando en un servidor. Espera a que termine o cancélalo antes de cambiar de cuenta.',
    'account.said.busy_game': 'Cierra el juego antes de cambiar de cuenta.',
    'account.said.busy_add': '{why} Después, añade la cuenta de nuevo.',
    'account.said.not_saved': 'Esa cuenta ya no está guardada en este PC.',
    'account.said.superseded': 'Mientras tanto se inició otra sesión.',
    'account.said.ended': 'La sesión de {name} ha caducado. Inicia sesión de nuevo.',
    'account.said.current': 'Es la cuenta que estás usando. Elige Cerrar sesión.',
    'account.said.join_sign_in': 'Inicia sesión y verifica tu cuenta de SixM para entrar en este servidor.',
    'account.said.join_name': 'Elige un nombre público único en tu cuenta antes de entrar.',
    'account.said.sign_in_first': 'Primero inicia sesión.',
    'account.said.service.code': 'Este código de inicio de sesión no es válido, ya se usó o ha caducado. Empieza de nuevo desde el launcher.',
    'account.said.service.ended': 'Esta cuenta ya no puede iniciar sesión.',
    'account.said.service.change': 'No se aceptó ese cambio.',

    'problem.retry': 'Reintentar',
    'problem.checking': 'Comprobando…',
    'problem.copy': 'Copiar detalles',
    'problem.copied': 'Detalles copiados. Envíalos al soporte de SixM.',
    'problem.said.offline': 'Sin conexión a Internet',
    'problem.said.offline.text': 'Windows indica que este PC no tiene conexión a Internet.',
    'problem.said.dns': 'Tu DNS bloquea el inicio de sesión de SixM',
    'problem.said.dns.text': 'Tu DNS da una dirección equivocada para %auth%. Tu cuenta está bien.',
    'problem.said.redirected': 'Tu conexión a Internet bloquea el inicio de sesión de SixM',
    'problem.said.redirected.text': 'Tu proveedor de Internet o tu DNS envía %auth% a una dirección que no es de SixM. SixM y tu cuenta están bien.',
    'problem.said.not_found': 'No se encontró la dirección del inicio de sesión de SixM',
    'problem.said.not_found.text': 'Puede que el inicio de sesión de SixM no funcione ahora mismo. Si otros jugadores pueden iniciar sesión, tu DNS o un filtro web retiene %auth%.',
    'problem.said.down': 'No se puede conectar con SixM',
    'problem.said.down.text': 'Puede que el inicio de sesión de SixM no funcione ahora mismo. Si otros jugadores pueden iniciar sesión, algo en este PC o en su red lo impide.',
    'problem.said.other_site': 'Un filtro web bloquea el inicio de sesión de SixM',
    'problem.said.other_site.text': 'Respondió otro sitio en lugar de %auth%, así que SixM se detuvo. Tu cuenta está bien.',
    'problem.said.inspected': 'Algo está abriendo la conexión segura de SixM',
    'problem.said.inspected.text': 'Windows no confía en el certificado recibido. Suele ser la protección web del antivirus, o una red del trabajo o de la escuela.',
    'problem.said.clock': 'Comprueba la fecha y la hora de este PC',
    'problem.said.clock.text': 'El reloj de este PC está mal, por eso Windows no acepta el certificado de %auth%.',
    'problem.said.certificate': 'El inicio de sesión de SixM tiene un problema de certificado',
    'problem.said.certificate.text': 'Puede que el inicio de sesión de SixM no funcione ahora mismo: el certificado de %auth% no es válido hoy.',
    'problem.said.cut': 'Se cortó la conexión de inicio de sesión',
    'problem.said.cut.text': 'Puede que el inicio de sesión de SixM no funcione ahora mismo. Si otros jugadores pueden iniciar sesión, lo impide un filtro web, una VPN o la protección web del antivirus.',
    'problem.said.busy': 'El inicio de sesión de SixM no respondió',
    'problem.said.busy.text': 'Puede que el inicio de sesión de SixM no funcione ahora mismo: la conexión funciona, pero no hubo respuesta a tiempo.',
    'problem.said.do.filter': 'Desactiva el filtro web de tu proveedor de Internet o de tu router (navegación segura, seguridad avanzada, control parental) o permite %auth% en él.',
    'problem.said.do.dns': 'Cambia tu DNS: Configuración de Windows > Red e Internet > tu conexión > Asignación de servidor DNS > Editar > Manual > IPv4 > DNS preferido 1.1.1.1.',
    'problem.said.do.doh': 'En Windows 11, activa DNS sobre HTTPS (plantilla automática) en la misma ventana: algunos proveedores cambian las respuestas DNS normales.',
    'problem.said.do.around': 'Una VPN también evita el bloqueo.',
    'problem.said.do.hotspot': 'Prueba con la conexión de tu móvil. Si así puedes iniciar sesión, tu conexión de casa bloquea SixM.',
    'problem.said.do.antivirus': 'En tu antivirus, permite %auth% en la protección web (análisis HTTPS). Deja el antivirus activado.',
    'problem.said.do.vpn': 'Si usas una VPN, desactívala y vuelve a intentarlo.',
    'problem.said.do.cable': 'Revisa el cable de red o la Wi-Fi.',
    'problem.said.do.firewall': 'Si otros sitios se abren, permite SixM en tu firewall.',
    'problem.said.do.others': 'Si otros sitios se abren, puede que SixM no funcione ahora mismo. Consulta %chat%.',
    'problem.said.do.windows': 'Instala las últimas actualizaciones de Windows.',
    'problem.said.do.clock': 'Configuración de Windows > Hora e idioma > Fecha y hora > Sincronizar ahora.',
    'problem.said.do.set_clock': 'Si la fecha o la hora de este PC están mal, ajústalas: Configuración de Windows > Hora e idioma > Fecha y hora > Sincronizar ahora.',
    'problem.said.do.wait': 'Espera unos minutos y vuelve a intentarlo. Para saber si hay una caída, consulta %chat%.',
    'problem.said.do.proxy': 'Windows está configurado para usar un proxy. Si no lo pusiste tú, desactívalo: Configuración > Red e Internet > Proxy.',

    'story.label': 'Sin partida guardada',
    'story.title': 'Aún no tienes una partida guardada de la historia',
    'story.text': 'Si entras ahora, empezará la primera misión en lugar del servidor. Necesitas una partida guardada en modo libre.',
    'story.chapter': 'Elegir una partida inicial',
    'story.offline': 'Jugar sin conexión y guardar en modo libre',
    'story.offline.failed': 'No se pudo iniciar el juego.',
    'story.join': 'Entrar de todos modos',
    'story.back': 'Volver',

    'stream.label': 'Contenido del servidor',
    'stream.title': '{server} envía su propio contenido',
    'stream.size': '{size}: {files}.',
    'stream.size.needed': '{size}: {files}. Para jugar aquí hacen falta {needed}.',
    'stream.sound.one': '{n} sonido', 'stream.sound.many': '{n} sonidos',
    'stream.texture.one': '{n} textura', 'stream.texture.many': '{n} texturas',
    'stream.model.one': '{n} modelo', 'stream.model.many': '{n} modelos',
    'stream.text': 'Solo archivos, nunca programas. SixM comprueba cada archivo y crea los archivos del juego en tu PC a partir de tu propio juego. Reinicia el juego antes de cambiar entre servidores con modelos propios. Los archivos se quedan en la caché hasta que la borres.',
    'stream.remember': ' Recordar para este servidor',
    'stream.all': 'Descargar y entrar',
    'stream.required': 'Solo lo necesario ({size})',
    'stream.none': 'Entrar sin el contenido',
    'stream.leave': 'No entrar',
    'stream.back': 'Volver',

    'update.trouble': 'SixM {version} ya está disponible, pero este PC no pudo actualizarse: {why}',
    'update.trouble.days': 'SixM lleva varios días sin poder buscar actualizaciones: {why}',
    'update.get': 'Descargar de %site%',
    'update.trouble.offline': 'no hay conexión a Internet.',
    'update.trouble.connection': 'la conexión con el servidor de descargas se corta.',
    'update.trouble.proxy': 'un proxy rechazó la conexión.',
    'update.trouble.certificate': 'se rechazó el certificado del servidor de descargas. Comprueba la fecha y la hora de este PC.',
    'update.trouble.server': 'el servidor de descargas no respondió bien.',
    'update.trouble.blocked': 'esta red bloquea el servidor de descargas.',
    'update.trouble.signature': 'respondió esta red en lugar del servidor de descargas. Inicia sesión en la red o prueba con otra.',
    'update.trouble.disk': 'no hay espacio libre suficiente. Libera 2 GB en la unidad de SixM.',
    'update.trouble.folder': 'SixM no puede escribir en su propia carpeta.',
    'update.trouble.antivirus': 'un antivirus lo bloqueó. Permite SixM en tu antivirus.',
    'update.trouble.policy': 'Windows no permite ejecutar el instalador en este PC.',
    'update.trouble.installer': 'la instalación no terminó.',
    'update.trouble.elsewhere': 'SixM también está instalado en otra carpeta.',
    'update.trouble.webview': 'no se pudo instalar Microsoft WebView2.',
    'update.trouble.stopped': 'su actualizador se cerró. Cierra SixM y ábrelo de nuevo.',
    'update.trouble.unknown': 'no se conoce el motivo.',
    'update.restart': 'Reiniciar',
    'update.restart.now': 'Reiniciar ahora',
    'update.hide': 'Ocultar hasta que SixM se reinicie',
    'update.hide.label': 'Ocultar el aviso de actualización',
    'update.said.ready': 'SixM {version} está listo. Reinicia para actualizar',
    'update.said.setup': 'SixM {version} está listo. SixM se reiniciará para actualizarse cuando termine de preparar tu copia del juego.',
    'update.said.game': 'SixM {version} está listo. SixM se reiniciará para actualizarse cuando salgas del juego.',
    'update.said.game_open': 'SixM {version} está listo. SixM se reiniciará para actualizarse cuando cierres el juego.',
    'update.said.server': 'SixM {version} está listo. SixM se reiniciará para actualizarse cuando se detenga el servidor local de pruebas.',

    'mods.label': 'Mods no permitidos',
    'mods.title': '{server} no permite tus mods',
    'mods.rules': 'Reglas del servidor: {rules}. {summary}',
    'mods.about': 'Tu ajuste guardado no cambia. Lo que elijas aquí solo vale para esta vez.',
    'mods.join': 'Entrar con {preset}',
    'mods.off': 'Desactivar {name} esta vez',
    'mods.off.many': '{n} extensiones',
    'mods.back': 'Volver',

    'play.state.idle': 'Sin jugar',
    'play.state.launching': 'Iniciando',
    'play.state.handshaking': 'Entrando',
    'play.state.connected': 'Jugando',
    'play.state.disconnecting': 'Saliendo',
    'play.state.failed': 'No se pudo entrar',
    'play.nearby': ' · {n} cerca',
    'play.see_details': 'Ver detalles',
    'play.leave': 'Salir',
    'play.cancel': 'Cancelar',
    'play.now': 'Jugando ahora',
    'play.joining': 'Entrando',
    'play.title': 'Encuentra un servidor y juega',
    'play.about': 'Explora servidores de la comunidad, compara la latencia y entra con un clic.',
    'play.joined': 'Entraste en {ms} ms.',
    'play.joined.nearby': 'Entraste en {ms} ms · {n} jugadores cerca.',
    'play.connecting': 'Conectando…',
    'play.leave_server': 'Salir del servidor',
    'play.play': 'Jugar',
    'play.browse': 'Ver servidores',
    'play.target': 'Entra en {server}',
    'play.target.ping': 'Entra en {server} · {ms} ms',
    'play.saves.title': 'Haz primero una copia de tus partidas. ',
    'play.saves.text': 'El juego en línea cambia tu mundo (punto de inicio, casa, vehículos).',
    'play.saves.ok': 'Entendido',
    'play.failed': 'El último intento de entrar falló.',
    'play.update': 'Reiniciar para actualizar',
    'play.update.by_hand': 'Cierra SixM y ábrelo de nuevo para actualizarlo. Si no funciona, instala la última versión de SixM desde %site%.',
    'play.open_install': 'Abrir la instalación',
    'play.recent': 'Seguir jugando',
    'play.popular': 'Servidores populares',
    'play.all': 'Ver todos los servidores →',
    'play.add.text': 'Añade el host de compatibilidad y el juego que instalaste para jugar.',
    'play.add': 'Añadir instalación',
    'play.installation': 'Instalación',
    'play.uses': 'Jugar usa {name}',
    'play.preset': 'Ajuste gráfico',
    'play.mod_preset': 'Ajuste de mods',
    'play.mod_preset.set': 'Ajuste de mods: {name}',
    'play.mods': 'Mods ',
    'play.mods.none': 'Sin extensiones',
    'play.mods.refused': 'No permitido en {server}',
    'play.mods.problems': '{n} de {all} no se pueden usar',
    'play.mods.ok': '{n} aprobadas',
    'play.profile': 'Perfil de inicio',
    'play.host': 'Host',
    'play.graphics': 'Gráficos',
    'play.multiplayer': 'Multijugador',
    'play.checking': 'SixM todavía está comprobando tus carpetas. Vuelve a intentarlo en un momento.',
    'play.offline': 'Jugar sin conexión',
    'play.offline.about': 'Inicia el juego sin entrar en un servidor. Entra más tarde para jugar en línea con él.',
    'play.offline.failed': 'No se pudo iniciar el juego.',
    'play.server': 'Servidor',
    'play.server.none': 'Ninguno elegido',
    'play.prepare': 'Preparar',
    'play.details': 'Detalles',
    'play.installations': 'Instalaciones',
    'play.installations.open': 'Abrir las instalaciones',
    'play.current': 'Jugando ahora',
    'play.reconnecting': 'Reconectando (intento {n} de {all})',
    'play.reconnecting.stop': 'Dejar de reconectar',
    'play.performance': 'Rendimiento',
    'play.logs': 'Registros',
    'play.leave.title': '¿Salir de este servidor?',
    'play.leave.text': '¿Desconectarte de {server}? Puedes entrar en otra sesión desde el launcher.',
    'play.latency': 'Latencia',
    'play.players': 'Jugadores',
    'play.cpu': 'CPU del juego',
    'play.gpu': 'GPU del juego',
    'play.repair': 'Reparar SixM',
    'play.repair.title': '¿Reparar SixM?',
    'play.repair.text': 'SixM se cierra, vuelve a descargar los archivos de esta versión y se abre. Permite antes SixM en tu antivirus, o puede volver a quitar el archivo.',
    'play.repair.ok': 'Reparar',
    'play.repair.by_hand': 'Instala SixM de nuevo desde %site% (permite antes SixM en tu antivirus).',
    'play.repair.failed': 'SixM no pudo iniciar la reparación.',
    'play.list.off': 'Este launcher todavía no tiene una lista de servidores. Añade un servidor por su dirección para jugar en él.',
    'play.list.loading.text': 'Cargando la lista de servidores…',
    'play.list.error': 'La lista de servidores no está disponible ahora mismo ({reason}). Aun así puedes añadir un servidor por su dirección.',
    'play.list.empty': 'Ahora mismo no hay servidores públicos en la lista. Puedes añadir un servidor por su dirección.',
    'play.list.loading': 'Cargando servidores',
    'play.list.none': 'No hay servidores en la lista',
    'play.list.add': 'Añadir un servidor',
    'play.sample': 'Es una entrada de ejemplo.',
    'play.owner': 'Pide al dueño la dirección, el puerto y la clave TLS del servidor.',
    'play.files.missing': 'Faltan archivos de SixM o no son los de este launcher. Elige Reparar SixM en Ajustes.',
    'play.files.folder': 'No se encontró SixM. Elige su carpeta en Ajustes.',
    'play.requirements': 'La instalación elegida no cumple los requisitos de este servidor.',
    'play.preset.set': 'Ajuste gráfico: {name}',

    'row.join': 'Entrar',
    'row.leave': 'Salir',
    'row.leaving': 'Saliendo…',
    'row.cancel': 'Cancelar',
    'row.sample': 'Ejemplo',
    'row.listing': 'Solo en la lista',
    'row.sample.join': 'Entrada de ejemplo',
    'row.owner': 'Faltan los datos de conexión del dueño',
    'row.busy': 'Sal antes del servidor actual',
    'row.star': 'Añadir a favoritos',
    'row.unstar': 'Quitar de favoritos',
    'row.star.label': 'Favorito: {server}',
    'row.modded': 'Con mods',
    'row.developer': 'Desarrollo',
    'row.advertises': 'El servidor anuncia: {rules}',
    'row.official': '✓ Oficial de SixM',
    'row.official.online': '✓ SixM oficial',
    'row.official.about': 'Servidor de la lista de SixM con clave fijada',
    'row.mine': 'Mi servidor',
    'row.sample.about': 'Entrada inventada para desarrollo. No se puede entrar.',
    'row.this_pc': 'Este PC',
    'row.added': 'Añadido',
    'row.kind.official': 'Servidor de SixM',
    'row.kind.community': 'Servidor de la comunidad',
    'row.requires': 'Necesita {what}',
    'row.met': 'Cumple los requisitos',
    'row.incompatible': 'No compatible',
    'row.check': 'Mira los requisitos',
    'row.ping.sample': 'Datos de ejemplo',
    'row.ping.checking': 'Comprobando',
    'row.ping.offline': 'Sin conexión',
    'row.ping.query': 'Ida y vuelta al servidor',
    'row.ping.connect': 'Tiempo de conexión',

    'setup.title': 'Instalaciones',
    'setup.count.one': '{n} instalación', 'setup.count.many': '{n} instalaciones',
    'setup.add': 'Añadir instalación',
    'setup.active': 'Activa',
    'setup.active.about': 'La que usa Jugar',
    'setup.empty': 'Todavía no hay ninguna instalación',
    'setup.empty.text': 'Añade el host y el juego que instalaste. SixM juega desde su propia copia.',
    'setup.name': 'Nombre de la instalación',
    'setup.renamed': 'Nombre cambiado',
    'setup.host': 'Host de compatibilidad',
    'setup.preset': 'Ajuste gráfico',
    'setup.browse': 'Examinar…',
    'setup.browse.hint': 'Elige la carpeta instalada con Examinar.',
    'setup.detect': 'Detectar',
    'setup.searching': 'Buscando…',
    'setup.matches.one': 'Se encontró {n} instalación.', 'setup.matches.many': 'Se encontraron {n} instalaciones.',
    'setup.choices': 'Elige una instalación',
    'setup.choices.more': 'Instalaciones disponibles',
    'setup.choice.unknown': '· versión desconocida',
    'setup.choice.selected': ' · Elegida',
    'setup.choice.best': ' · Recomendada',
    'setup.choice.unreviewed': ' · Sin revisar',
    'setup.choice.no_save': ' · Inicia el juego y guarda una vez',
    'setup.games': 'Instalaciones del juego',
    'setup.game': 'Juego {version}',
    'setup.use': 'Usar para jugar',
    'setup.uses': 'Jugar usa {name}',
    'setup.validate': 'Comprobar',
    'setup.validated': 'La instalación está lista.',
    'setup.checks.one': '{n} comprobación necesita atención.', 'setup.checks.many': '{n} comprobaciones necesitan atención.',
    'setup.duplicate': 'Duplicar',
    'setup.duplicated': 'Instalación duplicada',
    'setup.remove': 'Quitar',
    'setup.remove.title': '¿Quitar {name}?',
    'setup.remove.text': 'SixM olvida esta instalación. Tu juego, tus carpetas del host y tus partidas no se borran.',
    'setup.remove.copy': ' La copia preparada del host se queda en tu perfil del launcher hasta que la borres tú.',
    'setup.removed': 'Instalación quitada',
    'setup.step1': '1. Elige un host',
    'setup.copy': 'Copia de SixM',
    'setup.version': 'Versión detectada',
    'setup.version.unknown': 'Desconocida',
    'setup.original': 'Carpeta original',
    'setup.original.unknown': 'Carpeta no disponible o versión desconocida',
    'setup.original.check': 'Comprobar versión',
    'setup.original.update': 'Actualizar la copia de SixM a {version}',
    'setup.runtime': 'Componentes de SixM',
    'setup.card': 'Tarjeta gráfica',
    'setup.last': 'Último inicio',
    'setup.last.never': 'Nunca',
    'setup.custom': 'Nombre del host',
    'setup.custom.about': 'Cómo llamar a este host.',
    'setup.custom.mine': 'Mi host',
    'setup.step2': '2. Comprueba las carpetas',
    'setup.locations': 'Ubicaciones',
    'setup.untouched': 'Tu juego y tus partidas no se tocan. {storage}',
    'setup.storage': 'Cambiar el almacenamiento',
    'setup.folder': 'Carpeta del host',
    'setup.folder.prepared': 'Host preparado',
    'setup.folder.prepared.about': 'Actualizar el original no actualiza esta copia. Usa Examinar si moviste la carpeta original.',
    'setup.folder.vodka': 'Elige la carpeta que contiene vodka.exe o vodka-continued.exe.',
    'setup.folder.larp': 'Elige la carpeta de LarpCity: la que contiene bin, no la propia bin.',
    'setup.folder.port': 'Elige la carpeta de tu port: la que contiene su launcher.',
    'setup.folder.other': 'Elige tu carpeta de {host}.',
    'setup.limit': 'Se alcanzó el límite de búsqueda. Usa Examinar para otra carpeta.',
    'setup.limit.first': 'Puede haber más ubicaciones. Elige Detectar para buscar más a fondo.',
    'setup.game_folder': 'Carpeta del juego',
    'setup.game_folder.about': 'Elige la carpeta que contiene game_scarlett_master.exe.',
    'setup.open.host': 'Abrir la carpeta del host',
    'setup.open.prepared': 'Abrir la copia preparada',
    'setup.open.logs': 'Abrir los registros de la sesión',
    'setup.open.backups': 'Abrir las copias de los ajustes',
    'setup.more': 'Más opciones',
    'setup.found.none': 'Sin elegir todavía.',
    'setup.found.checking': 'Comprobando…',
    'setup.found.use': 'Usar {path}',
    'setup.found.version': 'versión {version} ({source})',
    'setup.found.unknown': 'versión desconocida',
    'setup.found.present': '{file} encontrado',
    'setup.found.missing': 'falta {file}',
    'setup.port.get': 'Obtener {host}',
    'setup.port.opened': 'Se abrió la página de versiones de {host}',
    'setup.port.wrong': 'Se detectó {port}. {why} ',
    'setup.port.holds': 'Esta carpeta contiene {port}. ',
    'setup.port.use': 'Usar {host}',
    'setup.port.set': 'El host es ahora {host}',
    'setup.gpu.unknown': 'No detectada',
    'setup.gpu.rdna_ok': '{gpu} · VODKA RDNA es la versión correcta para AMD Radeon',
    'setup.gpu.rdna_wrong': '{gpu} · VODKA RDNA es para AMD Radeon. ',
    'setup.gpu.rtx_ok': '{gpu} · cumple el requisito de NVIDIA RTX de VODKA',
    'setup.gpu.rtx_wrong': '{gpu} · VODKA necesita una tarjeta NVIDIA RTX',
    'setup.gpu.amd': '{gpu} · VODKA no funciona en AMD Radeon. Usa VODKA RDNA, la versión para AMD. ',
    'setup.gpu.other': '{gpu} · VODKA necesita NVIDIA RTX',
    'setup.gpu.larp': '{gpu} · DLSS y Reflex necesitan NVIDIA',
    'setup.rdna.wrong': 'Esta carpeta es VODKA para NVIDIA, no VODKA RDNA. ',
    'setup.rdna.wrong.text': 'Elige la carpeta donde extrajiste vodka-rdna-win64.zip (vodka.exe con play.ps1 o el README de vodka-rdna al lado), o elige arriba VODKA (NVIDIA RTX) si es la que quieres.',
    'setup.rdna.get': 'Obtener VODKA RDNA',
    'setup.rdna.opened': 'Se abrieron las versiones de VODKA RDNA',
    'setup.rdna': 'VODKA RDNA (AMD Radeon). ',
    'setup.rdna.text': 'Carga tu partida una vez en VODKA RDNA. Ciérralo y elige Preparar. No hace falta ningún ZIP. ',
    'setup.save': 'Partida',
    'setup.save.start': 'Partida inicial',
    'setup.save.about': 'Adelanta la historia. Antes se hace una copia de tu partida.',
    'setup.save.working': 'Descargando e instalando…',
    'setup.save.keep': 'Conservar la mía',
    'setup.save.go_back': 'Usa Restaurar para volver a tu propia partida.',
    'setup.save.title': '¿Empezar desde {save}?',
    'setup.save.text': 'Antes se hace una copia de tu partida actual. Descarga {size}.',
    'setup.save.use': 'Usar {save}',
    'setup.save.done': 'Partida inicial: {save}',
    'setup.save.restore': 'Restaurar la mía',
    'setup.save.restore.title': '¿Restaurar tu partida?',
    'setup.save.restore.text': 'Vuelve a poner la partida de {when}.',
    'setup.save.restore.last': 'tu última copia',
    'setup.save.restore.ok': 'Restaurar',
    'setup.save.restored': 'Tu partida ha vuelto',
    'setup.content': 'Contenido en línea',
    'setup.content.about': 'SixM comprueba tus archivos multijugador al iniciar.',
    'setup.content.repair': 'Reparar',
    'setup.content.back': 'Volver atrás',
    'setup.content.remove': 'Quitar el contenido en línea',
    'setup.content.remove.title': '¿Quitar el contenido de SixM Online?',
    'setup.content.remove.text': 'Tu partida guardada y tu host se quedan. Elige Reparar para volver a jugar en línea.',
    'setup.content.working': 'Actualizando el contenido…',
    'setup.zip.vodka': 'vodka-win64.zip de tu versión de VODKA',
    'setup.zip.amd': 'ZIP de la versión de larp-amd',
    'setup.zip.larp': 'ZIP FULL de la versión de LarpCity',
    'setup.zip.optional': 'Opcional: {zip}',
    'setup.zip.label': 'ZIP de la versión de {host}',
    'setup.zip.use': 'Usar un ZIP de la versión para reparar',
    'setup.now.working': 'Preparando tu copia multijugador…',
    'setup.now.checking': 'Comprobando tus carpetas…',
    'setup.now.unreachable': 'Una carpeta no responde. Mira más abajo.',
    'setup.now.host': 'Elige arriba tu carpeta de {host}.',
    'setup.now.game': 'Elige arriba tu carpeta del juego.',
    'setup.now.ready': 'Todo listo para preparar.',
    'setup.step3': '3. Preparar',
    'setup.preparing': 'Preparando…',
    'setup.retry': 'Reintentar la preparación',

    'mods.said.policy.standard': 'Estándar',
    'mods.said.policy.approved': 'Extensiones aprobadas',
    'mods.said.policy.freeroam': 'Freeroam con mods',
    'mods.said.policy.custom': 'Reglas propias',
    'mods.said.policy.developer': 'Pruebas de desarrollo',
    'mods.said.policy.version': 'El servidor envió una versión de reglas de mods que SixM no admite.',
    'mods.said.policy.list': 'El servidor envió una lista de paquetes aprobados que no es válida.',
    'mods.said.empty': 'Sin extensiones elegidas: todos los servidores aceptan este ajuste.',
    'mods.said.refused': 'Este servidor no permite {n} de las {all} extensiones elegidas.',
    'mods.said.all': 'Las reglas publicadas por este servidor permiten todas las extensiones elegidas.',
    'mods.said.none': 'Este servidor no permite extensiones del cliente.',
    'mods.said.silent': 'Este servidor no dice que permita extensiones, así que ninguna se da por permitida.',
    'mods.said.undescribed': 'Los paquetes sin descripción (sin sixm-mod.json) no pueden coincidir con la lista de un servidor.',
    'mods.said.approved': 'Aprobada por el servidor ({mod}).',
    'mods.said.other_version': 'El servidor exige otra versión u otro SHA-256 de este paquete.',
    'mods.said.category': 'El servidor permite extensiones de {category}.',
    'mods.said.local': 'El servidor no ha aprobado este paquete de ajustes locales ni su categoría.',
    'mods.said.exact': 'El servidor debe aprobar el ID, la versión y el SHA-256 exactos de este paquete.',

    'play.said.setup_busy': 'Espera a que termine de prepararse la instalación antes de entrar.',
    'play.said.setup_running': 'Espera a que termine de prepararse la instalación.',
    'play.said.moving': 'Espera a que SixM termine de mover tus copias preparadas.',
    'play.said.busy': 'Sal del servidor actual o cancela la entrada en curso antes de empezar otra.',
    'play.said.busy_connected': 'Ya estás conectado o conectándote. Sal primero.',
    'play.said.whiplash': 'Whiplash todavía no puede entrar en servidores de SixM: no tiene una interfaz de mods o complementos para la extensión de SixM. Elige una instalación de Larp en Ajustes.',
    'play.said.host': 'Elige una instalación de LarpCity o VODKA en Instalaciones para entrar en freeroam.',
    'play.said.host.offline': 'Elige una instalación de LarpCity o VODKA en Instalaciones.',
    'play.said.requirements': 'La instalación elegida no cumple los requisitos de este servidor.',
    'play.said.prepare': 'Prepara primero esta instalación: Instalaciones > Preparar.',
    'play.said.staged': 'Elige la carpeta de Larp preparada para este perfil de desarrollo.',
    'play.said.game': 'Elige la carpeta del juego que contiene el ejecutable compatible.',
    'play.said.setup_required': 'En Instalaciones, elige Preparar para configurar esta instalación.',
    'play.said.ipv4': 'La versión privada de desarrollo necesita una dirección IPv4 numérica del servidor.',
    'play.said.profile': 'El perfil de desarrollo necesita su instalación A o B y 127.0.0.1.',
    'play.said.sign_in': 'Inicia sesión y verifica tu cuenta de SixM para entrar en este servidor.',
    'play.said.username': 'Elige un nombre público único en Cuenta antes de entrar.',
    'play.said.https': 'Para entrar en un freeroam remoto hace falta un servicio de cuentas con HTTPS.',
    'play.said.key': 'Añade el servidor con la clave TLS de su dueño o elígelo en una lista HTTPS de confianza.',
    'play.said.content_changed': 'El contenido del servidor cambió. Actualiza la lista y vuelve a entrar.',
    'play.said.install_changed': 'La instalación cambió mientras entrabas. Vuelve a elegir Entrar.',
    'play.said.controller': 'No se puede comprobar el controlador de SixM instalado.',
    'play.said.no_answer': 'El servidor no respondió con su clave TLS de confianza. Comprueba su dirección, puerto y clave.',
    'play.said.removed': 'El servidor elegido ya no está en la lista.',
    'play.said.protocol': 'Esta alfa privada necesita el protocolo de servidor 1.2 de SixM.',
    'play.said.update': 'Actualización necesaria: este servidor necesita SixM {version} o posterior. Reinicia SixM para actualizar.',
    'play.said.admission': 'El servidor no anuncia una entrada compatible con cuentas de SixM ligada a su clave.',
    'play.said.offline.package': 'Para jugar sin conexión hace falta el paquete completo de SixM.',
    'play.said.offline.busy': 'El juego ya se está iniciando o está en línea.',
    'play.said.offline.failed': 'No se pudo iniciar el juego.',
    'play.said.no_server': 'ese servidor no existe',
    'play.said.sample': 'Es una entrada de ejemplo: no hay ningún servidor detrás.',
    'play.said.untrusted': 'Esta entrada no tiene datos de conexión de confianza. Pide al dueño la dirección, el puerto y la clave TLS.',
    'play.said.client': 'No se encontró sixm-client.exe.',
    'play.said.client.set': 'No se encontró sixm-client.exe. Elige la carpeta de SixM en Ajustes (contiene client\\sixm-client.exe).',
    'play.said.client.old': 'Este sixm-client.exe solo puede entrar en servidores de este PC (no tiene la opción --host). Elige en Ajustes una versión más nueva de SixM.',
    'play.said.secure': 'No se pudo crear una conexión segura con este servidor: {reason}',
    'play.said.account.offline': 'SixM no pudo conectar con el servicio de cuentas. Comprueba tu conexión y vuelve a elegir Entrar.',
    'play.said.account.session': 'SixM pidió entrar sin un servidor comprobado ni una sesión de cuenta activa.',
    'play.said.account.refused': 'No se admitió tu cuenta. Inicia sesión de nuevo y vuelve a intentarlo.',
    'play.said.pipe': 'SixM cerró su canal privado de inicio de sesión.',
    'play.said.runtime': 'No se pudo entrar.',
    'play.said.runtime.stopped': 'El controlador de SixM se detuvo (salida {code}). Comprueba el paquete de SixM y la configuración del host.',
    'play.said.client.stopped': 'El cliente de SixM se detuvo (código {code}).',
    'play.said.refused': 'Inicio de sesión rechazado: {reason}',
    'play.said.pass.server': 'No se aceptó tu cuenta de SixM: el pase no coincide con la dirección o la clave de este servidor. Si es un servidor antiguo, pide a su dueño que lo actualice.',
    'play.said.pass.address': 'Este servidor no aceptó el pase para su dirección o clave. Si es un servidor antiguo, pide a su dueño que lo actualice.',
    'play.said.pass.issuer': 'Este servidor confía en otro servicio de cuentas.',
    'play.said.pass.expired': 'Tu pase se rechazó por caducado. Comprueba que el reloj de este PC va bien y vuelve a entrar.',
    'play.said.pass.used': 'Tu pase ya se había usado. Vuelve a entrar.',
    'play.said.key.changed': 'La clave de seguridad de este servidor ha cambiado desde tu primera vez. Si su dueño dice que la cambió, elige confiar en la clave nueva; si no, no entres.',
    'play.said.key.listed': 'La clave de seguridad de este servidor no coincide con la de la lista de servidores. No entres; avisa al dueño del servidor.',
    'play.said.unreachable': 'No se pudo conectar con el servidor, o este cerró la conexión ({reason}).',
    'play.said.cold': 'El host no llegó a tener un personaje controlable tras iniciarse. Mira el juego y vuelve a intentarlo.',
    'play.said.timeout': 'Este paso tardó demasiado. Comprueba el servidor y el host y vuelve a intentarlo.',
    'play.said.open_game': 'Elige en Ajustes la instalación del juego abierto y vuelve a elegir jugar en línea.',
    'play.said.choose_server': 'Elige un servidor en el launcher y vuelve a elegir jugar en línea.',
    'play.said.now.validating': 'Comprobando la instalación',
    'play.said.now.authenticating': 'Iniciando sesión',
    'play.said.now.key': 'Conectando con el servidor y comprobando su clave TLS',
    'play.said.now.offline': 'Iniciando el juego sin conexión',
    'play.said.now.ready': 'Iniciando sesión para el juego abierto',
    'play.said.now.retry': 'Conexión interrumpida. Reintentando el inicio de sesión...',
    'play.said.now.client': 'Iniciando el cliente de SixM',
    'play.said.now.signing_in': 'Iniciando sesión en {server}',
    'play.said.now.signing_in_again': 'Iniciando sesión de nuevo',
    'play.said.now.joining': 'Entrando en {server}',
    'play.said.now.connected': 'Conectado a {server}',
    'play.said.now.leaving': 'Saliendo de {server}',
    'play.said.now.cancelled': 'Cancelado',
    'play.said.now.disconnected': 'Desconectado',
    'play.said.now.ended': 'Sesión terminada',
    'play.said.now.reconnecting': 'Se perdió la conexión con {server}. Reconectando en {s} s (intento {n} de {all}). Salir lo detiene.',
    'play.said.files.unknown': 'No se pudieron comprobar los archivos de SixM.',
    'play.said.files.missing': 'Falta el archivo {file} de SixM. Los antivirus suelen quitar o poner en cuarentena los archivos de SixM: permite SixM en tu antivirus (añade la carpeta de SixM como excepción) y elige Reparar SixM.',
    'play.said.files.blocked': 'No se puede abrir el archivo {file} de SixM (otro programa, normalmente el antivirus, lo bloquea). Los antivirus suelen quitar o poner en cuarentena los archivos de SixM: permite SixM en tu antivirus (añade la carpeta de SixM como excepción) y elige Reparar SixM.',
    'play.said.files.changed': 'El archivo {file} de SixM ha cambiado. Los antivirus suelen quitar o poner en cuarentena los archivos de SixM: permite SixM en tu antivirus (añade la carpeta de SixM como excepción) y elige Reparar SixM.',
    'play.said.compat.admits': 'Este servidor solo admite instalaciones de {hosts}; la elegida usa {host}.',
    'play.said.compat.headless': 'Este servidor solo admite instalaciones de {hosts}; este launcher entra con el cliente de pruebas de SixM.',
    'play.said.compat.checked': 'Necesita {what}. El servidor lo comprueba cuando entra el cliente de pruebas.',
    'play.said.compat.vehicles': 'Este servidor necesita vehículos en red, que ningún host compatible ofrece todavía.',
    'play.said.compat.path': 'Necesita {what}, que hoy solo ofrecen LarpCity y VODKA.',
    'play.said.compat.unknown': 'Necesita {what}, que este launcher no reconoce. El servidor decide cuando entres.',
    'play.said.folder.checking': 'SixM todavía está comprobando las carpetas de esta instalación. Vuelve a intentarlo en un momento.',
    'play.said.folder.host': 'SixM no puede acceder a la carpeta del host. Comprueba que su unidad o carpeta de red está conectada y vuelve a intentarlo.',
    'play.said.folder.game': 'SixM no puede acceder a la carpeta del juego. Comprueba que su unidad o carpeta de red está conectada y vuelve a intentarlo.',

    'setup.said.badge.checking': 'Comprobando…',
    'setup.said.badge.setup': 'Sin configurar',
    'setup.said.badge.experimental': 'Experimental',
    'setup.said.badge.unsupported': 'No compatible',
    'setup.said.badge.supported': 'Compatible',
    'setup.said.badge.untested': 'Sin probar todavía',
    'setup.said.badge.prepare': 'Falta prepararla',
    'setup.said.badge.recognised': 'Reconocida',
    'setup.said.badge.unreachable': 'Carpeta no accesible',
    'setup.said.badge.missing': 'Faltan componentes',
    'setup.said.badge.unavailable': 'Multijugador no disponible',
    'setup.said.checking': 'SixM está comprobando las carpetas de esta instalación.',
    'setup.said.checking.folder': 'Comprobando esta carpeta…',
    'setup.said.silent': 'Esta carpeta no responde. Comprueba que su unidad o carpeta de red está conectada y pulsa Comprobar.',
    'setup.said.unreadable': 'SixM no pudo leer esta carpeta.',
    'setup.said.missing': 'Esta carpeta no existe.',
    'setup.said.no_program': 'No hay ningún programa en esta carpeta.',
    'setup.said.no_files': 'Aquí no hay archivos de {host}.',
    'setup.said.no_game': 'En esta carpeta no están los datos del juego (MicrosoftGame.config).',
    'setup.said.choose.host': 'Elige la carpeta del host.',
    'setup.said.choose.game': 'Elige la carpeta del juego.',
    'setup.said.choose.larp': 'Elige la carpeta de Larp y la del juego.',
    'setup.said.choose.vodka': 'Elige la carpeta de VODKA y la del juego.',
    'setup.said.choose.rdna': 'Elige tu carpeta de VODKA RDNA (la que tiene vodka.exe) y la del juego.',
    'setup.said.choose.amd': 'Elige la carpeta de larp-amd y la del juego.',
    'setup.said.choose.lmb': 'Elige la carpeta de Larp More Better y la del juego.',
    'setup.said.choose.port': 'Elige la carpeta de tu port y la carpeta del juego.',
    'setup.said.not_there.host': 'El host no está en su carpeta.',
    'setup.said.not_there.game': 'El juego no está en su carpeta.',
    'setup.said.not_there.exe': 'El paquete del juego nombra un ejecutable que no está en la carpeta.',
    'setup.said.diagnostic': 'Esta versión de diagnóstico no inicia el juego.',
    'setup.said.diagnostic.join': 'Este launcher de diagnóstico no inicia el juego. Usa la alfa privada completa para entrar.',
    'setup.said.untested': 'SixM todavía no ha probado {host}: debería funcionar; avísanos si algo falla.',
    'setup.said.prepare': 'Usa Preparar una vez con esta instalación.',
    'setup.said.prepare.vodka': 'Usa Preparar una vez con esta instalación (desde tu carpeta de VODKA; el ZIP solo si SixM lo pide).',
    'setup.said.prepare.amd': 'Usa Preparar una vez con esta instalación (desde tu carpeta de larp-amd; el ZIP solo si SixM lo pide).',
    'setup.said.prepare.lmb': 'Usa Preparar una vez con esta instalación (desde tu carpeta de Larp More Better; el ZIP solo si SixM lo pide).',
    'setup.said.prepare.port': 'Ejecuta Preparar para multijugador una vez en esta instalación (desde la carpeta de tu port, sin ZIP).',
    'setup.said.prepare.rdna': 'Pulsa Preparar una vez con esta instalación (desde tu carpeta de VODKA RDNA, sin ZIP).',
    'setup.said.ready': '{host} está preparado para SixM.',
    'setup.said.ready.checked': '{host} está preparado para SixM. Al entrar se siguen comprobando los archivos exactos del host, del juego y de SixM.',
    'setup.said.ready.experimental': '{host} está preparado para SixM (experimental: sin comprobar todavía en una sesión real).',
    'setup.said.vodka.amd': 'VODKA solo admite tarjetas NVIDIA RTX: con AMD Radeon, usa VODKA RDNA.',
    'setup.said.vodka.rtx': 'VODKA solo admite tarjetas NVIDIA RTX.',
    'setup.said.rdna.amd': 'VODKA RDNA está hecho para tarjetas AMD Radeon.',
    'setup.said.d3d12.rdna': 'Falta Direct3D 12 de VODKA RDNA junto a vodka.exe. Inicia VODKA RDNA una vez con su propio launcher (vodka-launcher.exe): instala los componentes.',
    'setup.said.d3d12': 'Falta el Agility SDK de Direct3D 12 junto a vodka.exe. Instálalo antes con el propio launcher de VODKA (Runtimes).',
    'setup.said.whiplash': 'Whiplash no tiene una forma compatible de cargar la extensión de SixM, así que no puede entrar.',
    'setup.said.not_assessed': 'SixM no ha evaluado este host.',
    'setup.said.note.whiplash': 'Whiplash reconocido. El multijugador necesita un cargador de extensiones compatible.',
    'setup.said.note.amd': 'larp-amd 4.7 a 4.7.3 (iceboerg00): una versión derivada de LarpCity para tarjetas AMD con un cargador de mods más antiguo. SixM prepara su propia copia desde tu ZIP de larp-amd, con ViceHook en su propia carpeta para que nada se cargue dos veces; sin comprobar todavía en una sesión real.',
    'setup.said.note.vodka': 'Elige la carpeta que contiene vodka.exe. SixM hace una copia aparte.',
    'setup.said.note.larp': 'LarpCity 1.3.1, 1.3.0 o la versión previa 1.4-rc.1, para NVIDIA, AMD o Intel Arc (solo la 1.3.0 para NVIDIA está comprobada en una sesión real). Al entrar se comprueban las versiones del host preparado, del juego y de SixM.',
    'setup.said.note.name': 'Reconocido solo por el nombre del archivo.',
    'setup.said.note.unassessed': 'No evaluado por SixM. Reconocido solo por el nombre del archivo.',
    'setup.said.note.custom': 'Un host que SixM no conoce. No se sabe cómo se comporta.',
    'setup.said.port.no_mods': 'SixM no puede funcionar con esta versión de {port}, porque no tiene forma de cargar mods; instala {host} en su lugar.',
    'setup.said.port.incomplete': '{port} no está completo en esa carpeta. Instálalo de nuevo.',
    'setup.said.port.darner': 'Inicia Darner una vez con darner.exe y deja que cargue el juego (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.nerr': 'Inicia Nerr una vez con su propio launcher hasta que el juego funcione (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.lmb9': 'Inicia Larp More Better una vez con su propio launcher y deja que termine Native Setup (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.bogdy_deluxe': 'Inicia Victory Bogdy DELUXE una vez con su propio launcher hasta que el juego funcione (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.goldenhour': 'Inicia Golden Hour una vez con su propio launcher hasta que el juego funcione (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.hustler_amd': 'Inicia Hustler AMD una vez con su propio launcher hasta que el juego funcione (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.this': 'Inicia este port una vez con su propio launcher hasta que el juego funcione (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.larpsandwich': 'Ejecuta SETUP.cmd en la carpeta de LarpSandwich, inicia el juego una vez con LarpSandwich.exe (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.fidelity': 'Ejecuta SETUP.cmd en la carpeta de Fidelity, inicia el juego una vez con START.cmd (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.arcvi': 'Pulsa Set up en Arc VI.exe e inicia el juego una vez (así crea el programa de PC que SixM necesita), ciérralo y vuelve a pulsar Preparar.',
    'setup.said.port.wingvin': 'SixM no puede funcionar con WingVIn, porque WingVIn dibuja el juego con Vulkan y SixM necesita Direct3D 12; instala {host} en su lugar.',
    'setup.said.port.kittensx': 'SixM no puede funcionar con KittenSX, porque KittenSX dibuja el juego con Vulkan y SixM necesita Direct3D 12; instala {host} en su lugar.',
    'setup.said.port.enginehook': 'SixM no puede funcionar con EngineHook, porque no tiene forma de cargar los archivos de juego de SixM; instala {host} en su lugar.',
    'setup.said.port.pinga': 'SixM no puede iniciar PINGA, porque solo el launcher propio de PINGA puede preparar su controlador gráfico; instala {host} en su lugar.',
    'setup.said.port.pengvin': 'SixM no puede funcionar con PengVIn, porque PengVIn dibuja el juego con Vulkan y SixM necesita Direct3D 12; instala {host} en su lugar.',
    'setup.said.port.minixs': 'SixM no puede iniciar MiniXS, porque MiniXS inicia el juego a su manera; instala {host} en su lugar.',
    'setup.said.port.whiplash': 'Whiplash no puede cargar los archivos de SixM; instala LarpCity 1.3.1 en su lugar.',
    'setup.said.port.linux': 'SixM solo funciona en Windows y esta versión para Linux no puede cargar los archivos de SixM; en Windows, instala LarpCity 1.3.1.',
    'setup.said.check.host': 'Carpeta del host',
    'setup.said.check.game': 'Carpeta del juego',
    'setup.said.check.multiplayer': 'Multijugador',
    'setup.said.check.graphics': 'Ajustes gráficos',
    'setup.said.check.runtime': 'Paquete de SixM',
    'setup.said.check.card': 'Tarjeta gráfica',
    'setup.said.check.found': '{host} encontrado',
    'setup.said.check.package': 'Paquete del juego {version}',
    'setup.said.check.exe': 'El paquete nombra un ejecutable que falta.',
    'setup.said.check.writable': 'SixM puede escribir los ajustes gráficos de esta instalación.',
    'setup.said.check.pinned': 'Todos los archivos de SixM coinciden con este launcher.',
    'setup.said.check.differs': 'Los archivos de SixM no coinciden con esta versión del launcher.',
    'setup.said.check.no_card': 'No detectada',
    'setup.said.check.rdna_on_nvidia': '{gpu}: VODKA RDNA está hecho para AMD Radeon. Con NVIDIA, usa VODKA.',
    'setup.said.check.vodka_on_amd': '{gpu}: VODKA necesita NVIDIA RTX. Con AMD Radeon, usa VODKA RDNA.',
    'setup.said.check.vodka_other': '{gpu}: VODKA necesita NVIDIA RTX.',
    'setup.said.graphics.unread': 'SixM no pudo leer esta versión de Larp. Los ajustes gráficos están revisados para LarpCity 1.3.x.',
    'setup.said.graphics.larp': 'SixM no puede cambiar los gráficos de Larp {version} (solo los de 1.3.x). Cámbialos en el juego con F10.',
    'setup.said.graphics.vodka': 'SixM no puede cambiar los gráficos de este port. Cámbialos en el juego con F10 o en el launcher del port.',
    'setup.said.graphics.whiplash': 'Whiplash no puede entrar en servidores de SixM, así que SixM no lo configura.',
    'setup.said.graphics.none': 'SixM no tiene una forma revisada de configurar este host.',
    'setup.said.graphics.inspect': 'No se puede leer la carpeta del perfil.',
    'setup.said.graphics.local': 'Los cambios gráficos necesitan carpetas de perfil locales y sin enlaces.',
    'setup.said.graphics.prepare': 'Prepara primero esta instalación.',
    'setup.said.graphics.close': 'Cierra antes el juego.',
    'setup.said.hint.plain.game': 'Elige la carpeta que tiene game_scarlett_master.exe.',
    'setup.said.hint.plain.vodka': 'Elige la carpeta que tiene vodka.exe o vodka-continued.exe.',
    'setup.said.hint.plain.larp': 'Elige la carpeta que contiene bin\\larp.exe.',
    'setup.said.hint.plain.port': 'Elige la carpeta de tu port, la que contiene su launcher.',
    'setup.said.hint.deep': 'Estás una carpeta demasiado adentro. Elige {folder}.',
    'setup.said.hint.further': 'Los archivos están un paso más adentro. Elige {folder}.',
    'setup.said.hint.many': 'Esta carpeta contiene más de una copia. Elige {folder}.',
    'setup.said.hint.host': 'Esta es la carpeta del host. La carpeta del juego es la que tiene game_scarlett_master.exe.',
    'setup.said.hint.game': 'Esta es la carpeta del juego. La carpeta del host es {folder}.',
    'setup.said.hint.zip': 'Aquí solo está el ZIP. Extráelo (clic derecho > Extraer todo) y elige {folder}.',
    'setup.said.hint.own': 'Esta es la copia propia de SixM y está incompleta. Elige la carpeta donde descomprimiste tu port y vuelve a pulsar Preparar.',
    'setup.said.hint.source': 'Esto es el código fuente del port y no se puede iniciar. Descarga la versión lista para usar (no el código fuente) y elige su carpeta.',
    'setup.said.folder.game': 'la carpeta que tiene game_scarlett_master.exe',
    'setup.said.folder.vodka': 'la carpeta que tiene vodka.exe o vodka-continued.exe',
    'setup.said.folder.larp': 'la carpeta que contiene bin\\larp.exe',
    'setup.said.folder.port': 'la carpeta de tu port, la que contiene su launcher',
    'setup.said.do.host': 'Elige LarpCity o VODKA en una instalación de un launcher con cuentas.',
    'setup.said.do.busy': 'Termina la entrada o la preparación en curso antes de preparar una instalación.',
    'setup.said.do.unreachable': 'SixM no puede acceder a tu carpeta del host. Comprueba que su unidad o carpeta de red está conectada y vuelve a intentarlo.',
    'setup.said.do.close': 'Cierra antes el juego (sigue abierto también después de salir del modo en línea) y vuelve a pulsar Preparar.',
    'setup.said.do.new': 'Crea una instalación nueva en Ajustes.',
    'setup.said.do.vodka': 'Elige tu carpeta de VODKA (la que tiene vodka.exe o vodka-continued.exe).',
    'setup.said.do.port': 'Elige la carpeta de tu port.',
    'setup.said.do.larp': 'Elige la carpeta de Larp que contiene tu partida en modo libre.',
    'setup.said.do.own': 'Esa carpeta es parte de SixM. Elige la carpeta de tu propio VODKA o LarpCity.',
    'setup.said.do.zip.vodka': 'Elige el vodka-win64.zip oficial de tu versión de VODKA, o prepara sin ZIP desde tu carpeta de VODKA.',
    'setup.said.do.zip.amd': 'Elige el larp-amd-4.7.3.zip oficial (o de 4.7 a 4.7.2).',
    'setup.said.do.zip.larp': 'Elige el ZIP FULL oficial de LarpCity (1.3.1, 1.3.0 o 1.4-rc.1, para tu tarjeta gráfica).',
    'setup.said.do.content': 'Acción de contenido desconocida.',
    'setup.said.do.game': 'Elige la carpeta del juego compatible.',
    'setup.said.do.release': 'Esta versión no incluye una preparación comprobada.',
    'setup.said.do.script': 'No se encuentra el intérprete de scripts de Windows.',
    'setup.said.done.removed': 'Contenido en línea quitado.',
    'setup.said.done.restored': 'Contenido en línea {version} restaurado.',
    'setup.said.done.verified': 'Contenido en línea {version} comprobado.',
    'setup.said.stopped.save': 'El host está preparado, pero SixM no pudo guardar la instalación elegida. Comprueba los permisos del perfil del launcher y vuelve a intentarlo.',
    'setup.said.stopped.time': 'La preparación se detuvo a los 10 minutos. Cierra otros programas que usen la carpeta del juego o de la partida, comprueba el espacio libre y vuelve a intentarlo.',
    'setup.said.stopped.check': 'La copia preparada no pasó la comprobación de SixM. Vuelve a elegir Preparar; si se repite, envía a SixM Diagnósticos > Exportar.',
    'setup.said.stopped.wine': 'Wine no tiene un Windows PowerShell que funcione, así que SixM no pudo preparar esta instalación. Instala PowerShell 7 en este prefijo como powershell.exe y vuelve a intentarlo.',
    'setup.said.stopped.silent': 'La preparación se detuvo sin decir por qué (código de salida de Windows PowerShell {code}). Puede que la detuviera un programa de seguridad: permite SixM y vuelve a intentarlo, o envía a SixM Diagnósticos > Exportar.',
    'setup.said.stopped': 'La preparación se detuvo: {reason}',
    'setup.said.list.full': 'Como mucho 32 instalaciones.',
    'setup.said.list.none': 'Esa instalación no existe.',
    'setup.said.list.profiles': 'Como mucho 32 perfiles.',
    'setup.said.list.profile': 'Ese perfil no existe.',
    'setup.said.list.preset': 'Ese ajuste gráfico no existe.',
    'setup.said.list.first': 'Elige antes una instalación.',
    'setup.said.list.name': 'Ponle un nombre a la instalación.',
    'setup.said.list.busy': 'Espera a que termine la preparación antes de cambiar esta instalación.',
    'setup.said.list.missing': 'Esa carpeta no existe.',
    'setup.said.list.missing_path': 'Esa carpeta no existe: {path}',
    'setup.said.list.unreachable': 'SixM no puede acceder a esa carpeta. Comprueba que su unidad o carpeta de red está conectada: {path}',
    'setup.said.list.packaged': 'Usa el launcher completo de freeroam para preparar la instalación.',
    'setup.said.list.prepared': 'Elige una instalación de VODKA preparada.',
    'setup.said.list.release': 'Esa versión no existe.',
    'setup.said.list.browser': 'Windows no pudo abrir tu navegador.',
    'setup.said.list.no_port': 'En esta carpeta no hay ninguna versión conocida de GTA VI para PC.',
    'setup.said.list.detect': 'No se pudo terminar la búsqueda. Usa Examinar para elegir la carpeta.',
    'setup.said.save.chapter': 'Capítulo {n}',
    'setup.said.save.missions': 'Misiones {range} hechas',
    'setup.said.save.busy': 'Ya se está cambiando una partida.',
    'setup.said.save.no_backup': 'No hay ninguna copia que restaurar.',
    'setup.said.save.choose': 'Elige un capítulo.',
    'setup.said.save.restore': 'No se pudo restaurar tu partida: {reason}.',
    'setup.said.save.set': 'No se pudo poner la partida inicial: {reason}.',
    'setup.said.save.http': 'la descarga falló (HTTP {code})',
    'setup.said.save.differs': 'la descarga no coincide con la copia de SixM',
    'setup.said.save.extra': 'la partida contiene un archivo que SixM no espera',
    'setup.said.save.incomplete': 'la partida está incompleta',
    'setup.said.save.folder': 'no se pudo crear una carpeta para la copia',
    'setup.said.save.backup': 'no se pudo hacer una copia de tu partida',
    'setup.said.save.write': 'no se pudo escribir la partida',
    'setup.said.save.empty': 'la copia no tiene ninguna partida',
    'setup.said.save.copy': 'no se pudo copiar la copia de seguridad',
    'setup.said.save.place': 'no se pudo poner la copia en su sitio',
    'setup.said.source.file': 'versión del archivo',
    'setup.said.source.build': 'ID de compilación',
    'setup.said.source.folder': 'nombre de la carpeta',
    'setup.said.source.sixm': 'preparación de SixM',

    'play.said.step.shaders': 'Esperando a tener un personaje jugable ({min} min). El primer inicio puede tardar entre 30 y 45 minutos en preparar los shaders.',
    'play.said.step.port': 'SixM no puede entrar en esta versión del port: el juego funciona, pero la parte de SixM no. Cierra el juego y elige otro port en Instalaciones, por ejemplo Vodka Continued o LarpCity.',
    'play.said.step.walking': 'Si ya puedes caminar por el juego, SixM no puede entrar en esta versión del port: elige otro port en Instalaciones.',
    'play.said.step.walk': 'Vuelve al juego y camina hasta el punto marcado. La entrada sigue sola cuando llegues.',
    'play.said.step.sign_in': 'Iniciando sesión en el servidor.',
    'play.said.step.character': 'Preparando el personaje del servidor.',
    'play.said.step.world': 'Sincronizando el mundo compartido.',
    'play.said.step.spawn': 'Colocándote en el punto de inicio del servidor.',
    'play.said.step.connected': 'Conectado al mundo compartido.',
    'play.said.step.left': 'Saliste de SixM Online. El juego sigue abierto; entra de nuevo para volver a estar en línea.',
    'play.said.step.host': 'Comprobando la instalación elegida.',
    'play.said.step.back': 'Volviendo a estar en línea con el juego que ya está abierto.',
    'play.said.step.start': 'Iniciando la instalación de {host} elegida.',
    'play.said.step.offline': 'El juego está abierto sin conexión. Pulsa Entrar para conectarte con él.',
    'play.said.step.wait': 'Esperando a tener un personaje jugable.',
    'play.said.step.admission': 'Iniciando sesión en el servidor elegido.',
    'play.said.step.connect': 'Conectando con el servidor elegido con TLS fijado.',
    'play.said.step.disconnect': 'Desconectando del servidor.',
    'play.said.end.session': 'El servidor terminó la sesión: {why}. Mira {path}.',
    'play.said.end.stays': '{why}. El juego sigue abierto; pulsa Entrar para volver a conectarte',
    'play.said.end.version': 'el servidor no admite esta versión del cliente',
    'play.said.end.version.text': 'el servidor no admite esta versión del cliente ({text})',
    'play.said.end.capability': 'el servidor necesita una función que este cliente no tiene',
    'play.said.end.capability.text': 'el servidor necesita una función que este cliente no tiene ({text})',
    'play.said.end.marker': 'no llegaste a tiempo al punto marcado (a {m} m la última vez). Ve directo al punto, sal de cualquier vehículo y ponte encima',
    'play.said.end.silent': 'tu juego dejó de responder a SixM demasiado tiempo (una pausa larga, una pantalla de carga o un cierre inesperado)',
    'play.said.end.full': 'el servidor está lleno',
    'play.said.end.full.text': 'el servidor está lleno ({text})',
    'play.said.end.removed': 'te expulsaron del servidor',
    'play.said.end.removed.text': 'te expulsaron del servidor ({text})',
    'play.said.end.kicked': 'Decisión de {name}',
    'play.said.end.restart': 'el servidor se está reiniciando',
    'play.said.end.secure': 'el servidor necesita una conexión segura',
    'play.said.end.code': 'el servidor rechazó la sesión (código {code})',
    'play.said.end.game': 'El juego se cerró ({phase}, {code}). Ábrelo de nuevo para volver a conectarte. Mira {path}.',
    'play.said.end.save': 'Sesión iniciada, pero tu partida cargó fuera de la zona de inicio del servidor. Usa una partida en modo libre a menos de 2 m del punto de inicio y a menos de 0,25 m de su altura, y vuelve a entrar.',
    'play.said.end.walk': 'No llegaste al punto de inicio. En modo libre, camina hasta el punto marcado, a la misma altura, antes de que acabe el tiempo.',
    'play.said.end.position': 'SixM no pudo confirmar tu posición de inicio. El juego sigue abierto; vuelve al modo libre y pulsa Entrar de nuevo. Mira {path}.',
    'play.said.end.lucia': 'El personaje de esta partida todavía no se puede mostrar a otros jugadores. Carga una partida en modo libre con Lucia o Jason y pulsa Entrar.',
    'play.said.end.login': 'El servidor rechazó la cuenta.',
    'play.said.end.login.why': 'El servidor rechazó la cuenta: {why}',
    'play.said.end.login.inactive': 'tu inicio de sesión ya no está activo (cerraste la sesión, caducó o la cuenta está suspendida). Cierra la sesión, iníciala de nuevo en el launcher y entra.',
    'play.said.end.login.key': 'tu inicio de sesión se hizo para otra clave del servidor. Actualiza la lista de servidores y entra de nuevo; si sigue pasando, el dueño del servidor debe revisar su clave TLS.',
    'play.said.end.login.record': 'El launcher entregó datos de inicio de sesión no válidos.',
    'play.said.end.login.signing': 'Este servidor no pudo comprobar tu cuenta de SixM: todavía no tiene la clave de firma del servicio de cuentas. Inténtalo de nuevo en un minuto; si sigue pasando, avisa al dueño del servidor.',
    'play.said.end.login.clock': 'El servidor rechazó tu inicio de sesión por caducado o aún no válido: el reloj de este PC o el del servidor está mal. Revisa el reloj de este PC y entra de nuevo; si solo pasa en un servidor, avisa a su dueño.',
    'play.said.end.character': 'SixM Online no pudo cargar tu personaje. Intenta entrar de nuevo. Si vuelve a pasar, escribe a soporte.',
    'play.said.start.damaged': 'Los archivos de SixM están dañados. Reinstala SixM y vuelve a intentarlo.',
    'play.said.start.damaged.file': 'Los archivos de SixM están dañados ({file}). Reinstala SixM y vuelve a intentarlo.',
    'play.said.start.other': 'La instalación elegida contiene otro host. Prepárala de nuevo.',
    'play.said.start.build': 'El host elegido no es la versión revisada. Prepara esta instalación de nuevo.',
    'play.said.start.game': 'El perfil del host apunta a otra instalación del juego.',
    'play.said.start.open': 'Esta instalación ya tiene un juego abierto. Ciérralo o elige otra instalación antes de entrar.',
    'play.said.start.failed': 'El juego no se pudo iniciar. Mira {path}.',
    'play.said.start.failed.why': 'El juego no se pudo iniciar: {why} Mira {path}.',
    'play.said.start.failed.drive': 'El juego no se pudo iniciar: Windows avisa de un fallo en la unidad {drive}. Revisa la unidad o copia el juego a otra. Mira {path}.',
    'play.said.start.failed.check': 'El juego no se pudo iniciar (no se pudo comprobar su iniciador). Mira {path}.',
    'play.said.start.taken': 'Otro programa abrió esta instalación mientras entrabas.',
    'play.said.start.previous': 'SixM se actualizó con el juego abierto, y el juego sigue usando el SixM anterior ({file}). Cierra el juego y pulsa Entrar: SixM lo inicia con esta versión.',
    'play.said.start.copy': 'El archivo {file} de SixM en su copia del juego falta o no es el de esta versión. Puede que el antivirus lo haya quitado o cambiado: permite SixM en tu antivirus y pulsa Entrar de nuevo (o Preparar para multijugador).',
    'play.said.start.close': 'Jugar sin conexión inicia el juego por su cuenta; cierra antes el juego abierto.',
    'play.joined.toast': 'Entraste en {server} en {ms} ms',
    'play.not_joined': 'No se pudo entrar en el servidor',

    'prepare.said.drive': 'Elige una carpeta en una unidad local (como C:\\), no una carpeta de red o de la nube.',
    'prepare.said.redirected': 'No se admiten rutas redirigidas: {path} ({what} está en una carpeta enlazada o de la nube). {why} Después, vuelve a pulsar Preparar.',
    'prepare.said.damaged': 'Los archivos de preparación de SixM están dañados ({what}). Reinstala SixM y vuelve a intentarlo.',
    'prepare.said.d3d12.restore': 'No se pudo descargar Direct3D 12 de Microsoft. Comprueba tu conexión con api.nuget.org o instala Agility SDK 1.620.2 en VODKA y vuelve a intentarlo.',
    'prepare.said.d3d12.missing': 'A {host} le falta Direct3D 12. Instala el componente que corresponde en {same} y vuelve a intentarlo.',
    'prepare.said.d3d12.other': 'El Direct3D 12 que está junto a vodka.exe no es el que instala VODKA (Agility SDK 1.620.2). Reinstálalo con el propio launcher de VODKA (Runtimes) y vuelve a preparar.',
    'prepare.said.d3d12.check': 'Falló la comprobación de Direct3D 12. Vuelve a preparar.',
    'prepare.said.file.redirected': 'Archivo redirigido en tu carpeta de {host}: {file}',
    'prepare.said.file.name': 'SixM no puede copiar un archivo con este nombre de tu carpeta de {host}: {file}',
    'prepare.said.file.long': 'La ruta de un archivo es demasiado larga para Windows ({n} caracteres): {file}. Si pusiste ahí esa carpeta, sácala. Si no, elige una carpeta corta como C:\\SixM en Instalaciones > Cambiar el almacenamiento. Después, vuelve a pulsar Preparar.',
    'prepare.said.shaders.none': 'Tu carpeta de {host} todavía no tiene los shaders de sustitución (falta la carpeta shader-replace). Inicia {same} una vez con su propio launcher (los descarga), ciérralo y vuelve a pulsar Preparar.',
    'prepare.said.shaders': 'Tu carpeta de {host} todavía no tiene los shaders de sustitución. Inicia {same} una vez con su propio launcher (los descarga), ciérralo y vuelve a pulsar Preparar.',
    'prepare.said.shaders.zip': 'Ese ZIP no tiene los shaders de sustitución (shader-replace). Pulsa Preparar sin ZIP para que SixM los copie de tu carpeta de VODKA.',
    'prepare.said.amd.script': 'SixM no puede iniciar esta versión de larp-amd: su {script} inicia el juego de una forma que SixM no conoce. Instala larp-amd amd-4.7 o posterior.',
    'prepare.said.amd.none': 'SixM no puede iniciar esta versión de larp-amd: no tiene ninguno de los scripts de inicio que SixM conoce ({scripts}). Instala larp-amd amd-4.7 o posterior.',
    'prepare.said.amd.none_fork': 'SixM no puede iniciar esta versión de larp-amd: no tiene ninguno de los scripts de inicio que SixM conoce ({scripts}). Instala otra versión de {host}.',
    'prepare.said.dir': 'Carpeta de preparación inesperada.',
    'prepare.said.dir.unknown': 'Carpeta de preparación desconocida; los datos existentes se conservaron.',
    'prepare.said.dir.redirected': 'Carpeta de preparación redirigida; los datos existentes se conservaron.',
    'prepare.said.save.none': 'No se encontró ninguna partida. Inicia el juego una vez sin SixM, carga el modo libre, guarda y vuelve a intentarlo.',
    'prepare.said.save.redirected': 'Datos de la partida redirigidos: {file}',
    'prepare.said.save.changed': 'Tu partida cambió durante la preparación. Cierra el juego y vuelve a intentarlo.',
    'prepare.said.save.host_why': 'No se encontró ninguna partida de {host}. No sirven: {why}. Abre {same} con su propio launcher, entra en el juego y guarda una vez, cierra {again} y vuelve a pulsar Preparar. SixM buscó en: {where}.',
    'prepare.said.save.host': 'No se encontró ninguna partida de {host}. Abre {same} con su propio launcher, entra en el juego y guarda una vez, cierra {again} y vuelve a pulsar Preparar. SixM buscó en: {where}.',
    'prepare.said.folder.used': 'La carpeta de perfil de SixM contiene \'{file}\' ({path}). Elige una carpeta nueva y vacía. Deja donde están los archivos del juego y del host. En esta carpeta no va ningún ZIP.',
    'prepare.said.folder.now_used': 'La carpeta de perfil contiene ahora \'{file}\'. Elige una carpeta nueva y vacía.',
    'prepare.said.folder.other': 'Esa carpeta es de otra instalación. Elige una carpeta vacía.',
    'prepare.said.folder.drive': 'Elige una carpeta dentro de la unidad para la copia del juego de SixM.',
    'prepare.said.folder.own': 'Esa es la copia del juego de SixM. Elige tu propia carpeta del host (la que usas para jugar sin SixM) y vuelve a pulsar Preparar.',
    'prepare.said.folder.outside': 'Elige una carpeta de SixM fuera de las carpetas del juego y de VODKA/LarpCity.',
    'prepare.said.copy.extra': 'Una preparación anterior dejó un archivo de más en la copia de SixM ({file}).',
    'prepare.said.copy.differs': 'Un archivo de la copia de SixM no coincide con la versión revisada ({file}).',
    'prepare.said.copy.larp': 'El larp.exe de la copia de SixM no es el publicado para esta versión.',
    'prepare.said.copy.vodka': 'El vodka.exe de la copia de SixM no es el de esta versión.',
    'prepare.said.copy.d3d12': 'A la copia de VODKA de SixM le falta Direct3D 12.',
    'prepare.said.copy.user': 'Un Larp\\user.ps1 o user.env en la copia de SixM cambiaría cada inicio.',
    'prepare.said.copy.game': 'La copia de SixM apunta a otra carpeta del juego.',
    'prepare.said.copy.modules': 'Los módulos de la copia de SixM no son los de esta versión.',
    'prepare.said.copy.mods': 'Una preparación anterior dejó mods de más en la copia de SixM.',
    'prepare.said.copy.incomplete': 'La copia del juego de SixM está incompleta.',
    'prepare.said.copy.incomplete_do': 'La copia del juego de SixM está incompleta. Quita esta instalación en el launcher, añádela de nuevo y pulsa Preparar.',
    'prepare.said.copy.redirected': 'La copia del juego de SixM contiene un archivo o una carpeta redirigidos, así que SixM la deja como está. Quita esta instalación en el launcher, añádela de nuevo y pulsa Preparar.',
    'prepare.said.copy.in_use': 'La copia del juego de SixM está en uso (el juego, una sesión de SixM o una ventana abierta en ella). Ciérralo y vuelve a pulsar Preparar.',
    'prepare.said.copy.place': 'SixM no pudo poner en su sitio la copia terminada del juego ({why}). Puede que un programa de seguridad la esté analizando: espera un minuto y vuelve a pulsar Preparar; SixM conserva la copia y la usa.',
    'prepare.said.copy.rebuilt': 'SixM no pudo poner en su sitio la copia rehecha del juego ({why}); la copia anterior ha vuelto. Puede que un programa de seguridad la esté analizando: espera un minuto y vuelve a pulsar Preparar.',
    'prepare.said.copy.kept': 'SixM preparó tu perfil. Dejó en {path} archivos que no se pudieron mover. Cierra los archivos abiertos y vuelve a pulsar Preparar.',
    'prepare.said.close': 'Cierra el juego y vuelve a intentarlo.',
    'prepare.said.running': 'La preparación ya está en marcha. Espera a que termine y vuelve a intentarlo.',
    'prepare.said.version': 'Esta versión del juego no es compatible. SixM necesita la versión 1.0.2.1 del juego.',
    'prepare.said.release.pin': 'Falta la huella del contenido {name} en esta versión',
    'prepare.said.release.host': 'Esta versión no tiene un perfil para {host}.',
    'prepare.said.release.package': 'Esta versión no indica ningún paquete de {host} que preparar.',
    'prepare.said.fork': '{fork} se prepara como VODKA (-HostId vodka).',
    'prepare.said.zip.other': 'Ese ZIP es {zip}, pero tu carpeta es {host}. Pulsa Preparar sin ZIP y SixM lo copiará de esa carpeta.',
    'prepare.said.zip.other_pick': 'Ese ZIP es {zip}, pero tu carpeta es {host}. Pulsa Preparar sin ZIP y SixM lo copiará de esa carpeta (o elige {names}).',
    'prepare.said.zip.chose_rdna': 'Elegiste VODKA RDNA (AMD Radeon): pulsa Preparar sin ZIP y SixM lo copiará de esa carpeta.',
    'prepare.said.zip.chose_rdna_pick': 'Elegiste VODKA RDNA (AMD Radeon): pulsa Preparar sin ZIP y SixM lo copiará de esa carpeta (o elige {names}).',
    'prepare.said.zip.folder': 'Tu carpeta es {host}: pulsa Preparar sin ZIP y SixM lo copiará de esa carpeta.',
    'prepare.said.zip.folder_pick': 'Tu carpeta es {host}: pulsa Preparar sin ZIP y SixM lo copiará de esa carpeta (o elige {names}).',
    'prepare.said.port.no_mods': 'SixM no puede funcionar con esta versión de {port}, porque no tiene forma de cargar mods. Instala Vodka Continued o LarpCity en su lugar.',
    'prepare.said.port.other': 'Esa carpeta es {port}, no LarpCity. Elige Another port para esta instalación y vuelve a pulsar Preparar.',
    'prepare.said.port.lmb9': 'Esa carpeta es Larp More Better 0.9 o posterior. Elige Another port para esta instalación y vuelve a pulsar Preparar.',
    'prepare.said.port.changed': 'Un archivo de tu carpeta de {host} cambió mientras SixM lo copiaba ({file}). Cierra {same} y su launcher y vuelve a pulsar Preparar.',
    'prepare.said.zip.not_yours': 'Ese ZIP no es VODKA {version}. Tu carpeta de VODKA es {same}: elige el vodka-win64.zip de la versión v{again} de VODKA, o pulsa Preparar sin ZIP.',
    'prepare.said.zip.wrong': 'Ese ZIP no es la versión correcta. Elige el ZIP oficial de tu host.',
    'prepare.said.zip.not_vodka': 'Ese ZIP no es una versión de VODKA (no tiene vodka.exe en la raíz). Pulsa Preparar sin ZIP para usar tu carpeta de VODKA.',
    'prepare.said.zip.no_id': 'El vodka.exe de ese ZIP no tiene ID de compilación de VODKA, así que SixM no sabe qué VODKA es. Usa una versión oficial.',
    'prepare.said.build.vodka': 'SixM no puede usar esta versión de VODKA. Mira las versiones compatibles en %site%/docs/player-alpha.',
    'prepare.said.build.id': 'SixM no puede usar la compilación {id} de VODKA: consta que no funciona con SixM. Instala otra versión de VODKA.',
    'prepare.said.build.host': 'SixM no puede usar esta versión de {host}: consta que no funciona con SixM. Instala otra versión de {same}.',
    'prepare.said.host.not': 'Esa no es una carpeta de {host} (falta {file}). Elige la carpeta donde instalaste {same}.',
    'prepare.said.host.lmb9': 'SixM todavía no funciona con Larp More Better 0.9. Instala Larp More Better 0.8.1 en su propia carpeta, inícialo una vez y elige esa carpeta.',
    'prepare.said.host.lmb': 'Esa carpeta es Larp More Better, no LarpCity. Elige Larp More Better en esta instalación y vuelve a pulsar Preparar.',
    'prepare.said.host.addon': 'Este es un LarpCity reempaquetado que solo arranca desde su propia carpeta. Instala una versión original de LarpCity o VODKA y elige su carpeta.',
    'prepare.said.host.amd': 'Esa no es una carpeta de larp-amd. Elige la carpeta que contiene launcher.cmd.',
    'prepare.said.host.larp': 'Esa no es una carpeta de LarpCity compatible. Elige la carpeta que contiene bin\\larp.exe.',
    'prepare.said.host.vodka': 'Esa no es una carpeta de {host}. Elige la carpeta que contiene vodka.exe.',
    'prepare.said.file.unofficial': 'Un archivo de tu carpeta de {host} no es el oficial de {version} ({file}). Instala {same} de nuevo desde su versión oficial, inícialo una vez con su propio launcher y vuelve a pulsar Preparar.',
    'prepare.said.file.unofficial_zip': 'Un archivo de tu carpeta de {host} no es el oficial de {version} ({file}). Elige en su lugar el ZIP oficial.',
    'prepare.said.silent': 'La preparación se detuvo sin decir por qué.',

    'error.SIXM-AUTH-1001': 'Hay que iniciar sesión',
    'error.SIXM-AUTH-1001.fix': 'Inicia sesión en el launcher y vuelve a pulsar Entrar.',
    'error.SIXM-AUTH-1002': 'El servidor rechazó tu inicio de sesión',
    'error.SIXM-AUTH-1002.fix': 'Cierra la sesión, iníciala de nuevo y vuelve a entrar.',
    'error.SIXM-AUTH-1003': 'La comprobación de tu cuenta tardó demasiado',
    'error.SIXM-AUTH-1003.fix': 'Comprueba tu conexión a internet y vuelve a pulsar Entrar.',
    'error.SIXM-AUTH-1004': 'Demasiados intentos de inicio de sesión',
    'error.SIXM-AUTH-1004.fix': 'Espera un minuto y pulsa Entrar una vez.',
    'error.SIXM-AUTH-1005': 'Tu inicio de sesión no llegó al juego',
    'error.SIXM-AUTH-1005.fix': 'Actualiza SixM a la última versión y vuelve a pulsar Entrar. Tu juego sigue abierto.',
    'error.SIXM-AUTH-1006': 'El servidor no pudo comprobar tu cuenta',
    'error.SIXM-AUTH-1006.fix': 'Tu cuenta está bien. Avisa al dueño del servidor: sixm doctor (o doctor.ps1) en el servidor muestra qué comprobación falla, y su registro muestra login_refused con el motivo.',
    'error.SIXM-AUTH-1007': 'Inicio de sesión rechazado por caducado',
    'error.SIXM-AUTH-1007.fix': 'Activa la hora automática en la configuración de Windows y vuelve a entrar.',
    'error.SIXM-UPDATE-1001': 'No se pudo preparar el contenido en línea',
    'error.SIXM-UPDATE-1001.fix': 'Vuelve a pulsar Entrar: SixM repara su contenido solo.',
    'error.SIXM-UPDATE-1002': 'El contenido en línea se quitó o volvió a una versión anterior',
    'error.SIXM-UPDATE-1002.fix': 'Abre la instalación y elige Preparar, o reparar el contenido en línea si ya está preparada.',
    'error.SIXM-UPDATE-1003': 'Actualización necesaria',
    'error.SIXM-UPDATE-1003.fix': 'Elige Reiniciar para actualizar en el launcher (o cierra SixM y ábrelo de nuevo): instala la actualización.',
    'error.SIXM-NET-1001': 'Se perdió la conexión con el servidor',
    'error.SIXM-NET-1001.fix': 'El juego sigue abierto. Pulsa Entrar para volver a conectarte.',
    'error.SIXM-NET-1002': 'El servidor terminó la sesión',
    'error.SIXM-NET-1002.fix': 'Lee el motivo que aparece con este error.',
    'error.SIXM-NET-1003': 'No se pudo conectar con el servidor elegido',
    'error.SIXM-NET-1003.fix': 'Comprueba tu conexión a internet y si el servidor está en línea.',
    'error.SIXM-NET-1004': 'El servidor se está reiniciando',
    'error.SIXM-NET-1004.fix': 'Espera un minuto y pulsa Entrar.',
    'error.SIXM-INSTALL-1001': 'Los archivos de SixM están dañados o incompletos',
    'error.SIXM-INSTALL-1001.fix': 'Extrae de nuevo el paquete de SixM en una carpeta nueva.',
    'error.SIXM-INSTALL-1002': 'Archivos inesperados en la copia preparada del juego',
    'error.SIXM-INSTALL-1002.fix': 'Vuelve a elegir Preparar en la página Instalaciones del launcher.',
    'error.SIXM-INSTALL-1003': 'La copia preparada apunta a otra instalación del juego',
    'error.SIXM-INSTALL-1003.fix': 'Elige de nuevo la carpeta del juego en Instalaciones y prepárala.',
    'error.SIXM-GAME-1001': 'Versión del juego o del host no compatible',
    'error.SIXM-GAME-1001.fix': 'Usa la versión compatible del juego y la de Larp 1.3.0 que indica el launcher.',
    'error.SIXM-GAME-1002': 'El juego no se inició',
    'error.SIXM-GAME-1002.fix': 'Cierra las ventanas del juego que estén abiertas y vuelve a intentarlo.',
    'error.SIXM-GAME-1003': 'Ya hay un juego abierto',
    'error.SIXM-GAME-1003.fix': 'Cierra el juego abierto, o pulsa Entrar para jugar en línea con el juego que inició SixM.',
    'error.SIXM-GAME-1004': 'El juego se cerró durante la sesión',
    'error.SIXM-GAME-1004.fix': 'Inicia el juego de nuevo desde el launcher.',
    'error.SIXM-SPAWN-1001': 'No se pudo colocar tu personaje',
    'error.SIXM-SPAWN-1001.fix': 'Cierra el menú de pausa mientras entras.',
    'error.SIXM-SPAWN-1002': 'Tu personaje tardó demasiado en estar listo',
    'error.SIXM-SPAWN-1002.fix': 'Espera hasta que puedas caminar y pulsa Entrar.',
    'error.SIXM-SPAWN-1003': 'Este personaje todavía no puede jugar en línea',
    'error.SIXM-SPAWN-1003.fix': 'Carga una partida en modo libre en la que juegues con Lucia o Jason y pulsa Entrar. Tu juego sigue abierto.',
    'error.SIXM-UI-1001': 'El menú en línea del juego no está disponible',
    'error.SIXM-UI-1001.fix': 'Quita los demás mods de la carpeta de mods del juego.',
    'error.SIXM-UI-1003': 'Una página no se pudo abrir en el juego',
    'error.SIXM-UI-1003.fix': 'Actualiza SixM si el launcher lo ofrece, vuelve a entrar y abre la página otra vez.',
    'error.SIXM-UI-1002': 'El menú en línea no corresponde a esta versión del juego',
    'error.SIXM-UI-1002.fix': 'Verifica los archivos del juego en tu biblioteca y elige reparar el contenido en línea.',
    'error.SIXM-MOD-1001': 'Falta activar un mod necesario',
    'error.SIXM-MOD-1001.fix': 'Activa en el launcher los mods aprobados por el servidor y vuelve a entrar.',
    'error.SIXM-SRV-1001': 'La carpeta de datos del servidor no está configurada',
    'error.SIXM-SRV-1001.fix': 'Inicia el servidor con --data y una carpeta privada en la que pueda escribir.',
    'error.SIXM-SRV-1002': 'El inicio de sesión del servidor está mal configurado',
    'error.SIXM-SRV-1002.fix': 'Configura el modo de autenticación en gameplay.toml como explica la guía del servidor.',
    'error.SIXM-SEC-1001': 'Falló la comprobación de identidad del launcher',
    'error.SIXM-SEC-1001.fix': 'Cierra otros launchers y herramientas de SixM y vuelve a intentarlo.',
    'error.SIXM-DEV-1001': 'El diagnóstico de desarrollo no está configurado',
    'error.SIXM-DEV-1001.fix': 'Jugadores: inicia el juego con el botón Entrar del launcher.',
    'error.SIXM-GEN-1000': 'Error inesperado',
    'error.SIXM-GEN-1000.fix': 'Copia los detalles del error y crea un paquete de ayuda en Diagnósticos.',
  },
};
const LANGUAGES = [['en', 'English'], ['es', 'Español']];
// A language is offered once Play, the mod question and Installations are translated as well, with the sentences the launcher,
// Prepare and servers show there. Still English there: the join controller's integrity and developer refusals (Private-Pair.ps1, Install-GameContent.ps1,
// Prepare-OnlineContent.ps1; shown after a translated title), the hover details of an unsupported port and preset names.
const LANGUAGE_READY = true;
const tr = (() => {
  let texts = TEXT.en, heard = null;
  // This distribution's services by name; launcher.state brings them (service.json).
  let service = { auth: 'the account service', site: 'the website', chat: "your community's pages" };
  const named = (text) => text.replace(/%(auth|site|chat)%/g, (_, name) => service[name]);
  const nodes = (id, values = {}) => named(texts[id] ?? TEXT.en[id] ?? id).split(/\{(\w+)\}/).map((part, i) => (i % 2 ? values[part] ?? '' : part));
  const say = (id, values) => nodes(id, values).join('');
  say.nodes = nodes;
  say.count = (id, n, values) => say(id + (n === 1 ? '.one' : '.many'), { n, ...values });
  say.language = 'en';
  say.service = (names) => { if (names) service = names, heard = null; };
  // The launcher's "language" setting (launcher.json) or Windows' language ("es-MX"); true when it changed. English for none
  // or one this page does not have.
  say.use = (language) => {
    const before = say.language;
    language = String(language || '').toLowerCase().split('-')[0];
    say.language = LANGUAGES.some(([id]) => id === language) ? language : 'en';
    texts = TEXT[say.language];
    return say.language !== before;
  };
  // A sentence from C++ in the player's language; what has no id stays as it is. Texts put together from several sentences
  // are taken apart; "SIXM-NET-1001: ..." goes by its code. Asked again on every redraw, so answers are kept.
  const templates = () => heard ??= Object.keys(TEXT.en).filter((id) => id.includes('.said.')).map((id) => {
    const parts = named(TEXT.en[id]).split(/\{(\w+)\}/);
    return { id, names: parts.filter((_, i) => i % 2), size: parts.filter((_, i) => !(i % 2)).join('').length,
      match: new RegExp('^' + parts.map((x, i) => (i % 2 ? '(.+)' : x.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'))).join('') + '$') };
  }).sort((a, b) => a.names.length - b.names.length || b.size - a.size); // whole sentences first, then the most exact one
  const one = (text) => {
    for (const { id, names, match } of templates()) {
      const found = match.exec(text);
      if (found) return say(id, Object.fromEntries(names.map((name, i) => [name, say.said(found[i + 1])])));
    }
    return null;
  };
  const several = (text) => {
    const parts = text.split(/(?<=[.!?)]) +/), out = [];
    for (let i = 0, n; i < parts.length; i = n) {
      let said = null;
      for (n = parts.length; n > i && (said = one(parts.slice(i, n).join(' '))) == null;) n--;
      if (said == null) n = i + 1;
      out.push(said ?? parts[i]);
    }
    return out.join(' ');
  };
  const coded = (text) => {
    const [, code, rest] = /^(SIXM-[A-Z]+-\d{4}): (.*)$/s.exec(text) || [];
    if (!code || !(('error.' + code) in TEXT.en)) return null;
    const title = TEXT.en['error.' + code] + '. ', fix = ' ' + TEXT.en['error.' + code + '.fix'];
    let why = rest.startsWith(title) ? rest.slice(title.length) : rest;
    if (why.endsWith(fix)) why = why.slice(0, -fix.length);
    const said = several(why);
    // The controller's own words stay only where they say more than the title: a server's reason, an error without a code.
    const keep = said !== why || ['SIXM-NET-1002', 'SIXM-AUTH-1002', 'SIXM-GEN-1000'].includes(code);
    return code + ': ' + say('error.' + code) + '. ' + (keep ? said + ' ' : '') + say('error.' + code + '.fix');
  };
  const label = (text) => { // "Supported: LarpCity 1.3.1 is prepared for SixM."
    const [, head, rest] = /^([^:.]{3,30}): (.+)$/s.exec(text) || [];
    const said = head && one(head);
    return said ? said + ': ' + say.said(rest) : null;
  };
  let kept = new Map(), keptFor = 'en';
  say.said = (text) => {
    if (say.language === 'en' || !text) return text;
    if (keptFor !== say.language || kept.size > 500) kept = new Map(), keptFor = say.language;
    if (!kept.has(text)) kept.set(text, coded(text) ?? one(text) ?? label(text) ?? several(text));
    return kept.get(text);
  };
  return say;
})();
// ---- end of texts ---------------------------------------------------------------------------
const LANGUAGE_ROW = LANGUAGE_READY || SELFTEST;

// The brand pictures (brand/logo.png, brand/banner.jpg) are not part of the public source: without them their place stays empty.
const noPicture = (img) => { if (img instanceof HTMLImageElement && (img.getAttribute('src') || '').startsWith('brand/')) img.style.visibility = 'hidden'; };
document.addEventListener('error', (e) => noPicture(e.target), true);
for (const img of document.querySelectorAll('img[src^="brand/"]')) if (img.complete && !img.naturalWidth) noPicture(img);

// ---- DOM helpers ----------------------------------------------------------------------------
function h(tag, attrs, ...children) {
  const el = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs || {})) {
    if (k.startsWith('on') && typeof v === 'function') el.addEventListener(k.slice(2), v);
    else if (k === 'class') el.className = v;
    else if (k === 'html') el.innerHTML = v; // constant markup only (icons, avatars with an escaped letter), never data
    else if (v !== false && v !== null && v !== undefined) el.setAttribute(k, v === true ? '' : v);
  }
  for (const c of children.flat(Infinity)) if (c !== null && c !== undefined && c !== false) el.append(c instanceof Node ? c : String(c));
  return el;
}
const $ = (s) => document.querySelector(s);
// replaceChildren without the nulls that conditional children leave (it would print "null").
const fill = (el, ...kids) => el.replaceChildren(...kids.flat(Infinity).filter((k) => k !== null && k !== undefined && k !== false));
const ICON = {
  star: '<svg viewBox="0 0 24 24"><path d="m12 3.5 2.6 5.3 5.9.9-4.3 4.1 1 5.8L12 16.9l-5.2 2.7 1-5.8-4.3-4.1 5.9-.9z"/></svg>',
  search: '<svg viewBox="0 0 24 24"><circle cx="11" cy="11" r="6.5"/><path d="m20 20-4.2-4.2"/></svg>',
  close: '<svg viewBox="0 0 24 24"><path d="M6 6l12 12M18 6 6 18"/></svg>',
  play: '<svg viewBox="0 0 24 24"><path class="solid" d="M7 4.8v14.4a.8.8 0 0 0 1.2.7l11.5-7.2a.8.8 0 0 0 0-1.4L8.2 4.1a.8.8 0 0 0-1.2.7z"/></svg>',
  refresh: '<svg viewBox="0 0 24 24"><path d="M20 11a8 8 0 1 0-2.3 5.7M20 4v7h-7"/></svg>',
  plus: '<svg viewBox="0 0 24 24"><path d="M12 5v14M5 12h14"/></svg>',
  user: '<svg viewBox="0 0 24 24"><circle cx="12" cy="8.5" r="3.6"/><path d="M5 19.5c1.2-3.4 3.9-5 7-5s5.8 1.6 7 5"/></svg>',
};

// ---- state ----------------------------------------------------------------------------------
const S = {
  servers: new Map(), order: [], settings: {}, connection: { state: 'idle' }, local: {}, directory: {},
  lastServer: '', clientAvailable: false,
  page: 'home', selected: null, search: '', view: 'all', region: '', mode: '', notFull: false, hasPlayers: false,
  sort: { key: 'players', asc: false }, log: [], diag: null, adding: false,
  account: { state: 'unavailable' }, accountView: 'browser', accountEmail: '', accountBusy: false, outbox: null,
  install: { profiles: [], active: '', hosts: [] }, installCandidates: null, setupArchives: new Map(),
  // B011: the Installations page selection and checks, graphics state and draft, performance samples.
  instSel: '', validation: new Map(), gfx: null, gfxDraft: null, perf: null,
  // C017: mod library state, page selection and filters, server rules filter, policy checks per server.
  mods: null, modSel: null, modTab: 'library', modSearch: '', modCat: '', modState: '', modFound: null, modPresetSel: '', rules: '', modCheck: new Map(),
};
const all = () => S.order.map((id) => S.servers.get(id)).filter(Boolean);
const dev = () => !!S.settings.developer_mode;

function apply(state) {
  S.service = state.service || {};
  tr.service(state.service);
  S.servers = new Map(state.servers.map((s) => [s.id, s]));
  S.order = state.servers.map((s) => s.id);
  S.settings = state.settings;
  S.connection = state.connection;
  S.local = state.local;
  S.directory = state.directory || {};
  S.lastServer = state.last_server;
  S.clientAvailable = state.client_available;
  S.runtimePackage = state.runtime_package;
  S.runtimeProblem = state.runtime_problem || '';
  S.canRepair = !!state.can_repair;
  S.account = state.account || S.account;
  if (tr.use(LANGUAGE_ROW ? S.settings.language || (SELFTEST ? 'en' : navigator.language) : 'en')) { // without the row nobody could change it back
    renderUpdateBanner();
    renderSession();
    renderNav();
    renderAccountNav();
  }
  document.body.classList.toggle('reduce-motion', !!S.settings.reduce_motion);
  $('#nav-developer').hidden = !dev();
  if (S.page === 'developer' && !dev()) go('settings');
}
async function reload() {
  apply(await msix.request('launcher.state'));
  render();
}
function toast(text, kind = '') {
  const t = h('div', { class: 'toast ' + kind }, tr.said(text));
  $('#toasts').append(t);
  setTimeout(() => t.remove(), 4200);
}
async function act(method, args, okText) {
  try {
    const r = await msix.request(method, args);
    if (okText) toast(okText, 'good');
    return r;
  } catch (e) {
    toast(e.message || String(e), 'bad');
    throw e;
  }
}
const quiet = (p) => p.catch(() => {});

// ---- formatting -----------------------------------------------------------------------------
function pingEl(s) {
  if (s.source === 'dev') return h('span', { class: 'ping ok', title: tr('row.ping.sample') }, h('i', { class: 'dot' }), s.ping_ms + ' ms');
  if (s.ping_ms == null) {
    const label = s.reach === 'checking' ? tr('row.ping.checking') : s.reach === 'offline' ? tr('row.ping.offline') : '—';
    return h('span', { class: 'ping dim' }, h('i', { class: 'dot' }), label);
  }
  const cls = s.ping_ms < 60 ? 'good' : s.ping_ms < 130 ? 'ok' : 'bad';
  return h('span', { class: 'ping ' + cls, title: tr(s.measured_by === 'query' ? 'row.ping.query' : 'row.ping.connect') }, h('i', { class: 'dot' }), s.ping_ms + ' ms');
}
function playersEl(s) {
  if (s.players == null) return h('span', { class: 'r-players dim' }, '—');
  return h('span', { class: 'r-players' }, String(s.players), s.max_players ? h('small', {}, ' / ' + s.max_players) : null);
}
// B011: what the server states it requires (A014), checked against the selected installation.
function compatTag(s) {
  const c = s.compat;
  if (!c || c.state === 'open' || c.state === 'ok') return (s.requires && s.requires.length) ? h('span', { class: 'tag', title: tr('row.requires', { what: s.requires.join(', ') }) }, tr('row.met')) : null;
  return h('span', { class: 'tag ' + (c.state === 'incompatible' ? 'incompatible' : 'sample'), title: tr.said(c.reasons.join(' ')) }, tr(c.state === 'incompatible' ? 'row.incompatible' : 'row.check'));
}
function officialOnline(s) {
  return s.source === 'official' && s.id === 'sixm-official-online' && s.pinned === true;
}
function homeLists(servers) {
  const recent = servers.filter((s) => s.recent != null && !officialOnline(s)).sort((a,b) => a.recent - b.recent).slice(0,4);
  const listed = servers.filter((s) => ['official', 'directory', 'dev'].includes(s.source));
  const popular = listed.filter((s) => !recent.includes(s)).sort((a,b) =>
    Number(officialOnline(b)) - Number(officialOnline(a)) ||
    (b.players ?? -1) - (a.players ?? -1) ||
    a.name.localeCompare(b.name, undefined, { sensitivity: 'base', numeric: true })).slice(0,6);
  return { recent, listed, popular };
}
function sourceTag(s) {
  if (s.source === 'official' && ['sixm-official-online','sixm-official-freeroam'].includes(s.id) && s.pinned)
    return h('span', { class: 'tag official', title: tr('row.official.about') }, tr(officialOnline(s) ? 'row.official.online' : 'row.official'));
  if (s.source === 'hosted') return h('span', { class: 'tag mine' }, tr('row.mine'));
  if (s.source === 'dev') return h('span', { class: 'tag sample', title: tr('row.sample.about') }, tr('row.sample'));
  if (s.source === 'local') return h('span', { class: 'tag test' }, tr('row.this_pc'));
  if (s.source === 'custom') return h('span', { class: 'tag mine' }, tr('row.added'));
  return null;
}
const subline = (s) => [s.mode, s.region, s.source === 'custom' ? s.address : ''].filter(Boolean).join(' · ') || s.address || tr(s.source === 'official' ? 'row.kind.official' : 'row.kind.community');
const fmtUptime = (s) => (s >= 3600 ? Math.floor(s / 3600) + 'h ' : '') + Math.floor((s % 3600) / 60) + 'm ' + String(s % 60).padStart(2, '0') + 's';
const fmtBytes = (b) => (b == null ? '—' : b > 1048576 ? (b / 1048576).toFixed(1) + ' MiB' : b > 1024 ? (b / 1024).toFixed(1) + ' KiB' : b + ' B');
const fmtTime = (ms) => new Date(ms).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
const fmtClock = (ms) => new Date(ms).toLocaleTimeString([], { hour12: false });

// ---- navigation -----------------------------------------------------------------------------
function renderNav() {
  for (const b of document.querySelectorAll('#nav button')) {
    b.title = tr('nav.' + b.dataset.page);
    if (b.id !== 'nav-account') b.querySelector('span').textContent = b.title;
  }
  $('#nav').lang = tr.language;
}
function go(page) {
  if (page === 'developer' && !dev()) page = 'settings';
  S.page = page;
  for (const b of document.querySelectorAll('#nav button')) b.setAttribute('aria-current', b.dataset.page === page ? 'page' : 'false');
  for (const p of document.querySelectorAll('.page')) p.classList.toggle('active', p.id === 'page-' + page);
  if (['settings', 'installations', 'home'].includes(page)) quiet(loadInstall());
  if (page === 'graphics') quiet(loadGraphics(S.gfx && S.gfx.install ? S.gfx.install.id : S.install.active));
  if (['mods', 'home', 'servers'].includes(page)) quiet(loadMods(page === 'mods' && S.mods && S.mods.install ? S.mods.install : S.install.active));
  watchPerformance(page === 'performance' || (page === 'home' && busy()));
  if (page === 'diagnostics') quiet(loadDiagnostics());
  if (page === 'controls') { S.capture = null; quiet(loadControls()); }
  if (page === 'account' && S.account.service && S.account.service === S.service.accounts && S.account.state === 'signed_out') {
    quiet(checkAccountAvailability());
  }
  if (page === 'developer') loadDiag();
  if (page === 'hosting' && !worldUI.loaded && !worldUI.pending) quiet(loadWorlds());
  render();
}
for (const b of document.querySelectorAll('#nav button')) b.addEventListener('click', () => go(b.dataset.page));

// ---- connection -----------------------------------------------------------------------------
const busy = () => ['launching', 'handshaking', 'connected', 'disconnecting'].includes(S.connection.state);
const here = (s) => S.connection.server_id === s.id && busy();
// One question at a time. A new one answers the open one with "back": the page behind a question can still be reached with
// the keyboard, and whoever asked must not wait for a question that is gone.
let openDialog = null;
const dialogOpens = (back) => { const old = openDialog; openDialog = null; if (old) old(); openDialog = back; };
// A second press while the first still checks or asks is ignored: a question drawn over another left the first unanswered.
let joining = false;
async function join(id) {
  if (joining) return;
  joining = true;
  try { await joinNow(id); } finally { joining = false; }
}
async function joinNow(id) {
  const s = S.servers.get(id);
  if (!s) return;
  if (S.runtimePackage && checking(activeInstall())) return toast(tr('play.checking'));
  if (!s.connectable) return toast(tr(s.source === 'dev' ? 'play.sample' : 'play.owner'), 'bad');
  if (!S.clientAvailable || S.runtimeProblem) { toast(S.runtimePackage ? (S.runtimeProblem || tr('play.files.missing')) : tr('play.files.folder'), 'bad'); go('settings'); return; }
  // B011: requirements the server states that the selected installation cannot meet, before Join.
  if (s.compat && s.compat.state === 'incompatible') return toast(s.compat.reasons[0] || tr('play.requirements'), 'bad');
  // C017: a mod preset the server's advertised rules do not permit: choose another, or turn extensions
  // off for this join. Nothing is bypassed and the saved preset is not changed.
  const choose = async () => {
    const c = await msix.request('launcher.mods', { action: 'check', server: id, install: S.install.active || undefined });
    return c.check.state === 'prohibited' ? modChoice(s, c) : {};
  };
  let extra = {};
  if (S.mods) { // checked for the installation Play uses, whatever the Mods page last showed
    try { extra = await choose(); } catch { extra = {}; }
    if (extra === null) return;
  }
  if (!await storyChoice()) return;
  // Server-sent game content (sounds, textures, models): the player decides before anything is downloaded.
  if (s.stream && s.stream.files > 0) {
    const approval = StreamConsent.approval(s.stream);
    const consent = await streamChoice(s);
    if (consent === null) return;
    extra = { ...extra, stream_consent: consent, stream_approval: approval };
  }
  try {
    try {
      await act('launcher.connect', { id, ...extra });
    } catch (error) {
      if (error.code !== 'mods_prohibited') throw error;
      const again = await choose();
      if (!again) return;
      await act('launcher.connect', { id, ...extra, ...again });
    }
  } catch (error) {
    if (S.runtimePackage && ['unsupported_host', 'host_missing', 'game_missing', 'setup_required', 'folder_checking', 'folder_unreachable'].includes(error.code)) {
      closeDetails();
      S.instSel = S.install.active;
      go('installations');
      await loadInstall();
    } else if (['sign_in', 'public_username_required'].includes(error.code)) {
      closeDetails();
      S.accountError = error.message;
      go('account');
      renderAccount();
    } else throw error;
  }
}
// No story save in SixM's copy (starting_save.hpp story(): only when that is certain): a server would drop the player into
// the first mission. Says so before Join and what to do; the player can always join anyway.
async function storyChoice() {
  const p = activeInstall();
  if (!S.runtimePackage || !p || !p.prepared) return true;
  // Join never waits long for this: no answer within a second and a half counts as "not known".
  const st = await Promise.race([msix.request('launcher.starting_save', { action: 'story', id: p.id }).catch(() => ({})), wait(1500)]);
  if (!st || st.story !== 'no') return true;
  return new Promise((resolve) => {
    const root = $('#modal-root');
    const done = (v) => { openDialog = null; fill(root); document.removeEventListener('keydown', key, true); resolve(v); };
    const key = (e) => { if (e.key === 'Escape') { e.stopPropagation(); done(false); } };
    dialogOpens(() => done(false));
    document.addEventListener('keydown', key, true);
    const chapter = () => { done(false); closeDetails(); S.instSel = p.id; go('installations'); quiet(until(() => $('#starting-save'), 5000).then(() => $('#starting-save').focus())); };
    const offline = () => { done(false); act('launcher.play_offline', {}).catch((e) => toast(e.message || tr('story.offline.failed'), 'bad')); };
    fill(root, h('div', { class: 'modal-back', onclick: (e) => { if (e.target === e.currentTarget) done(false); } },
      h('div', { class: 'modal wide', role: 'dialog', lang: tr.language, 'aria-modal': 'true', 'aria-label': tr('story.label'), id: 'story-choice' },
        h('h2', {}, tr('story.title')),
        h('p', {}, tr('story.text')),
        h('div', { class: 'choice-list' },
          h('button', { class: 'btn primary', id: 'story-chapter', onclick: chapter }, tr('story.chapter')),
          h('button', { class: 'btn', id: 'story-offline', onclick: offline }, tr('story.offline')),
          h('button', { class: 'btn', id: 'story-join', onclick: () => done(true) }, tr('story.join'))),
        h('div', { class: 'modal-actions' }, h('button', { class: 'btn quiet', id: 'story-back', onclick: () => done(false) }, tr('story.back'))))));
    setTimeout(() => $('#story-chapter').focus(), 0);
  });
}
const leave = () => act('launcher.disconnect');
const toggleFav = (s) => act('launcher.favourite', { id: s.id, on: !s.favourite });

function joinButton(s, size = 'small') {
  if (here(s)) {
    return h('button', { class: 'btn danger ' + size, onclick: (e) => { e.stopPropagation(); quiet(leave()); } },
      tr(S.connection.state === 'connected' ? 'row.leave' : S.connection.state === 'disconnecting' ? 'row.leaving' : 'row.cancel'));
  }
  const blocked = s.compat && s.compat.state === 'incompatible';
  const off = !s.connectable || busy() || blocked;
  return h('button', { class: 'btn ' + (size === 'small' ? '' : 'primary ') + size, disabled: off,
    title: !s.connectable ? tr(s.source === 'dev' ? 'row.sample.join' : 'row.owner') : busy() ? tr('row.busy') : blocked ? tr.said(s.compat.reasons.join(' ')) : '',
    onclick: (e) => { e.stopPropagation(); quiet(join(s.id)); } }, tr(s.connectable ? 'row.join' : s.source === 'dev' ? 'row.sample' : 'row.listing'));
}

function renderSession() {
  const c = S.connection;
  const box = $('#session');
  const live = c.state === 'connected';
  const state = ['idle', 'launching', 'handshaking', 'connected', 'disconnecting', 'failed'].includes(c.state) ? tr('play.state.' + c.state) : c.state;
  const cls = live ? 'good' : busy() ? 'busy' : c.state === 'failed' ? 'bad' : '';
  fill(box, 
    h('div', { class: 's-state' }, h('i', { class: 'dot ' + cls }), h('span', {}, state)),
    live || busy() ? h('div', { class: 's-name', title: c.server_name }, c.server_name) : null,
    live ? h('div', { class: 's-meta' }, fmtUptime(c.uptime_s) + (c.others_visible ? tr('play.nearby', { n: c.others_visible }) : '')) : null,
    c.state === 'failed' ? h('div', { class: 's-meta', title: tr.said(c.last_error) }, tr('play.see_details')) : null,
    live || ['launching', 'handshaking'].includes(c.state) ? h('button', { class: 'btn small', onclick: () => quiet(leave()) }, tr(live ? 'play.leave' : 'play.cancel')) : null);
}

// ---- play (home) ----------------------------------------------------------------------------
function quickTarget() {
  const last = S.servers.get(S.lastServer);
  if (last && last.connectable) return last;
  const recent = all().filter((s) => s.recent != null && s.connectable).sort((a, b) => a.recent - b.recent)[0];
  if (recent) return recent;
  const fav = all().find((s) => s.favourite && s.connectable);
  if (fav) return fav;
  return all().filter((s) => s.source === 'directory' && s.reach !== 'offline').sort((a, b) => (b.players ?? -1) - (a.players ?? -1))[0];
}
function renderHome() {
  const t = quickTarget();
  const c = S.connection;
  const live = c.state === 'connected';
  const page = $('#page-home');
  page.lang = tr.language;
  page.setAttribute('aria-label', tr('play.play'));
  const { recent, listed, popular } = homeLists(all());
  fill(page, 
    h('div', { class: 'hero' },
      h('img', { src: 'brand/banner.jpg', alt: '' }),
      h('div', { class: 'hero-body' },
        h('div', { class: 'hero-kicker' }, live ? tr('play.now') : busy() ? tr('play.joining') : 'SixM'),
        h('h1', {}, live || busy() ? c.server_name : tr('play.title')),
        h('p', {}, live
          ? tr(c.others_visible ? 'play.joined.nearby' : 'play.joined', { ms: c.join_ms, n: c.others_visible })
          : busy() ? (tr.said(c.detail) || tr('play.connecting')) : tr('play.about')),
        h('div', { class: 'hero-actions' },
          live || busy()
            ? h('button', { class: 'btn large danger', onclick: () => quiet(leave()) }, tr(live ? 'play.leave_server' : 'play.cancel'))
            : h('button', { class: 'btn primary large', id: 'play', disabled: !t || (S.runtimePackage && checking(activeInstall())), onclick: () => t && quiet(join(t.id)), html: ICON.play + '<span>' + tr('play.play') + '</span>' }),
          !live && !busy() ? h('button', { class: 'btn large', onclick: () => go('servers') }, tr('play.browse')) : null,
          t && !live && !busy() ? h('span', { class: 'hero-target' }, tr.nodes(t.ping_ms != null ? 'play.target.ping' : 'play.target', { server: h('b', {}, t.name), ms: t.ping_ms })) : null))),
    h('div', { class: 'home-body' },
      live || busy() ? sessionPanel() : launchProfile(t),
      // SixM changes the player's game world when it goes online (position, home, vehicles, its own game
      // content), so players are told to back up their saves first. Dismissable; shown again for a new notice.
      S.settings.save_notice_seen === false ? h('div', { class: 'note warn save-notice', id: 'save-notice', role: 'note' },
        h('b', {}, tr('play.saves.title')),
        tr('play.saves.text'),
        h('button', { class: 'btn small', style: 'margin-left:10px', onclick: () => quiet(saveSetting({ save_notice_seen: true }, '')) }, tr('play.saves.ok'))) : null,
      !live && !busy() ? accountProblem() : null,
      c.state === 'failed' ? h('div', { class: 'note bad', style: 'margin:0', id: c.update_required ? 'update-required' : null }, tr.said(c.last_error) || tr('play.failed'),
        // 0.2.41.1: the server needs a newer SixM. Restart to update: the update agent installs it and opens SixM again.
        c.update_required ? h('button', { class: 'btn primary small', id: 'update-required-restart', style: 'margin-left:10px', onclick: () => quiet(restartForUpdate()) }, tr('play.update')) : null,
        c.update_required ? h('button', { class: 'btn small', id: 'update-required-get', style: 'margin-left:10px', onclick: () => quiet(act('launcher.open_download', {})) }, tr('update.get')) : null,
        S.runtimeProblem ? repairButton() : null,
        S.runtimePackage && activeInstall() && !activeInstall().multiplayer.join && !checking(activeInstall()) ? h('button', { class: 'btn small', style: 'margin-left:10px', onclick: () => { S.instSel = S.install.active; go('installations'); } }, tr('play.open_install')) : null) : null,
      recent.length ? h('section', {},
        h('div', { class: 'section-head' }, h('h2', {}, tr('play.recent'))),
        serverList(recent, { head: false })) : null,
      // Popular servers: the directory's busiest, minus the ones already under "Continue playing".
      popular.length || !listed.length ? h('section', {},
        h('div', { class: 'section-head' }, h('h2', {}, tr('play.popular')),
          h('button', { class: 'link', onclick: () => go('servers') }, tr('play.all'))),
        popular.length ? h('div', { class: 'home-popular' }, serverList(popular, { head: false })) : directoryEmpty()) : null));
}
// B011: the active launch profile: installation, host, graphics preset, multiplayer state, target.
function launchProfile(t) {
  const st = S.install;
  const p = activeInstall();
  if (!p) {
    if (!st.account_setup && !st.profiles.length) return null; // diagnostic launchers join without one
    return h('div', { class: 'launch-strip empty', id: 'launch-profile' }, h('span', { class: 'muted' }, tr('play.add.text')),
      h('button', { class: 'btn small primary', onclick: () => go('installations') }, tr('play.add')));
  }
  const sel = h('select', { id: 'play-install', 'aria-label': tr('play.installation') }, st.profiles.map((x) => h('option', { value: x.id }, x.name)));
  sel.value = st.active;
  sel.addEventListener('change', async () => { await installAct({ action: 'activate', id: sel.value }, tr('play.uses', { name: (st.profiles.find((x) => x.id === sel.value) || {}).name })); quiet(loadMods(sel.value)); });
  const pre = h('select', { id: 'play-preset', 'aria-label': tr('play.preset') }, presets().map((x) => h('option', { value: x.id }, x.name)));
  pre.value = p.graphics_preset;
  pre.addEventListener('change', () => quiet(assignPreset(p.id, pre.value)));
  const cell = (label, ...v) => h('div', { class: 'ls-cell' }, h('small', {}, label), v);
  // C017: the mod preset for this installation, switchable here; Clean Multiplayer is the default.
  const mp = S.mods && S.mods.install === p.id ? (() => {
    const s = h('select', { id: 'play-mods', 'aria-label': tr('play.mod_preset') }, S.mods.presets.map((x) => h('option', { value: x.id }, x.name)));
    s.value = S.mods.active_preset;
    s.addEventListener('change', () => quiet(modsCall({ action: 'preset_assign', preset: s.value, install: p.id }, tr('play.mod_preset.set', { name: modPreset(s.value).name }))));
    return s;
  })() : h('b', {}, '…');
  const mpre = activeModPreset();
  const notPermitted = t && mpre && mpre.items.length && !(t.mods && t.mods.extensions);
  const modNote = !mpre || !mpre.items.length ? tr('play.mods.none')
    : notPermitted ? tr('play.mods.refused', { server: t.name })
    : mpre.check.problems ? tr('play.mods.problems', { n: mpre.check.problems, all: mpre.items.length }) : tr('play.mods.ok', { n: mpre.items.length });
  return h('div', { class: 'launch-strip', id: 'launch-profile', role: 'group', 'aria-label': tr('play.profile') },
    cell(tr('play.installation'), sel),
    cell(tr('play.host'), h('b', { id: 'play-host' }, hostLine(p))),
    cell(tr('play.graphics'), pre),
    h('div', { class: 'ls-cell ls-mods' }, h('small', {}, tr('play.mods'), h('span', { class: 'ls-note' + (notPermitted || (mpre && mpre.check.problems) ? ' bad' : ''), id: 'play-mods-note' }, modNote)), mp),
    cell(tr('play.multiplayer'), mpBadge(p.multiplayer, 'play-mp')),
    // SixM Online: start the game single player; Join later goes online with the same game.
    p.multiplayer.join && S.runtimePackage && !['launching', 'connected', 'handshaking'].includes((S.connection || {}).state)
      ? h('button', { class: 'btn small', id: 'play-offline', title: tr('play.offline.about'), onclick: () => act('launcher.play_offline', {}).catch((e) => toast(e.message || tr('play.offline.failed'), 'bad')) }, tr('play.offline'))
      : null,
    h('div', { class: 'ls-cell ls-server' }, h('small', {}, tr('play.server'), t && t.mods && t.mods.modded ? h('span', { class: 'ls-note' }, ' ' + tr.said(t.mods.label)) : null),
      h('b', { class: 'ellipsis', title: t ? t.name : '' }, t ? t.name : tr('play.server.none'))),
    !p.multiplayer.join && S.runtimePackage
      ? h('button', { class: 'btn small', id: 'play-fix', title: tr.said(p.multiplayer.reason), onclick: () => { S.instSel = p.id; go('installations'); } }, tr(p.multiplayer.state === 'setup_required' ? 'play.prepare' : 'play.details'))
      : h('button', { class: 'icon-btn', title: tr('play.installations'), 'aria-label': tr('play.installations.open'), html: '<svg viewBox="0 0 24 24"><path d="m9 6 6 6-6 6"/></svg>', onclick: () => { S.instSel = p.id; go('installations'); } }));
}
// B011: while a session runs: what is playing, its state and measured indicators, and controls.
function sessionPanel() {
  const c = S.connection, p = activeInstall();
  return h('div', { class: 'session-panel', id: 'session-panel' },
    h('div', { class: 'sp-main' },
      h('small', { id: c.reconnecting ? 'session-reconnecting' : null }, c.state === 'connected' ? tr('play.current') : c.reconnecting ? tr('play.reconnecting', { n: c.reconnecting.try, all: c.reconnecting.of }) : tr('play.joining')),
      h('b', {}, c.server_name || ''),
      h('span', { class: 'muted' }, [p ? hostLine(p) : '', p ? presetLabel(p.graphics_preset) : '', c.state === 'connected' ? fmtUptime(c.uptime_s) : tr.said(c.detail)].filter(Boolean).join(' · '))),
    h('div', { class: 'sp-metrics', id: 'session-metrics' }, sessionMetrics()),
    h('div', { class: 'sp-actions' },
      h('button', { class: 'btn small', onclick: () => go('performance') }, tr('play.performance')),
      h('button', { class: 'btn small quiet', onclick: () => go('graphics') }, tr('play.graphics')),
      p ? h('button', { class: 'btn small quiet', onclick: () => quiet(act('launcher.installation_folder', { id: p.id, which: 'logs' })) }, tr('play.logs')) : null,
      h('button', { class: 'btn small danger', id: 'session-stop', onclick: async () => {
        if (c.state !== 'connected' || await modal({ title: tr('play.leave.title'), text: tr('play.leave.text', { server: c.server_name }), ok: tr('play.leave'), danger: true }))
          quiet(leave());
      } }, c.state === 'connected' ? tr('play.leave') : c.reconnecting ? tr('play.reconnecting.stop') : tr('play.cancel'))));
}
// 0.2.43: SixM's own files failed their check (antivirus removed or changed one). Repair reinstalls this release's files
// (the update agent, exit code 77); a launcher not installed by SixM Setup cannot, and says what to do instead.
function repairButton() {
  return h('button', { class: 'btn primary small', id: 'repair-sixm', style: 'margin-left:10px', onclick: () => quiet(repairSixm()) }, tr('play.repair'));
}
async function repairSixm() {
  if (!S.canRepair) return toast(tr('play.repair.by_hand'), 'bad');
  if (!await modal({ title: tr('play.repair.title'), text: tr('play.repair.text'), ok: tr('play.repair.ok') })) return;
  const r = await act('launcher.repair_files', {});
  if (r && r.ok === false) toast(r.reason || tr('play.repair.failed'), 'bad');
}
function sessionMetrics() {
  const l = (S.perf && S.perf.latest) || {}, s = (S.perf && S.perf.session) || {};
  const m = (k, v) => h('div', {}, h('small', {}, k), h('b', { class: 'num' }, v == null ? '—' : v));
  return [m(tr('play.latency'), s.ping_ms != null ? s.ping_ms + ' ms' : null), m(tr('play.players'), s.players != null ? s.players + (s.max_players ? ' / ' + s.max_players : '') : null),
    m(tr('play.cpu'), pct(l.game_cpu)), m(tr('play.gpu'), pct(l.game_gpu))];
}
function renderSessionMetrics() {
  const box = $('#session-metrics');
  if (box) fill(box, sessionMetrics());
}
function directoryEmpty() {
  const d = S.directory;
  const text = !d.state || d.state === 'off'
    ? tr('play.list.off')
    : d.state === 'loading' ? tr('play.list.loading.text')
    : d.state === 'error' ? tr('play.list.error', { reason: tr.said(d.message) })
    : tr('play.list.empty');
  return h('div', { class: 'list-empty' }, h('b', {}, tr(d.state === 'loading' ? 'play.list.loading' : 'play.list.none')), text,
    h('div', {}, h('button', { class: 'btn', onclick: () => { S.adding = true; go('servers'); } }, tr('play.list.add'))));
}

// ---- server list ----------------------------------------------------------------------------
function serverList(list, { head = true } = {}) {
  const th = (key, label, cls) => h('button', { class: (cls || '') + (S.sort.key === key ? ' sorted' + (S.sort.asc ? ' asc' : '') : ''),
    onclick: () => { S.sort = { key, asc: S.sort.key === key ? !S.sort.asc : key === 'name' || key === 'ping' }; renderServers(); } }, label);
  return h('div', { class: 'list' },
    head ? h('div', { class: 'list-head' }, h('span'), th('name', 'Server'), th('players', 'Players'), th('ping', 'Ping', 'h-ping'), h('span')) : null,
    list.map(serverRow));
}
function serverRow(s) {
  const star = h('button', { class: 'icon-btn star', 'aria-pressed': s.favourite ? 'true' : 'false', title: tr(s.favourite ? 'row.unstar' : 'row.star'),
    'aria-label': tr('row.star.label', { server: s.name }), html: ICON.star, onclick: (e) => { e.stopPropagation(); quiet(toggleFav(s)); } });
  return h('div', { class: 'row' + (S.selected === s.id ? ' selected' : '') + (here(s) ? ' current' : ''), 'data-id': s.id,
    onclick: () => openDetails(s.id), ondblclick: () => quiet(join(s.id)) },
    star,
    h('div', { class: 'r-name' },
      h('div', { class: 'r-title' }, h('b', {}, s.name), sourceTag(s), compatTag(s),
        s.mods && s.mods.modded ? h('span', { class: 'tag modded', title: tr('row.advertises', { rules: tr.said(s.mods.label) }) }, tr(s.mods.mode === 'developer' ? 'row.developer' : 'row.modded')) : null),
      h('div', { class: 'r-sub' }, subline(s))),
    playersEl(s),
    h('span', { class: 'r-ping' }, pingEl(s)),
    h('div', { class: 'r-action' }, joinButton(s)));
}
function filtered() {
  const q = S.search.trim().toLowerCase();
  const list = all().filter((s) => {
    if (S.view === 'favourites' && !s.favourite) return false;
    if (S.view === 'recent' && s.recent == null) return false;
    if (S.region && s.region !== S.region) return false;
    if (S.mode && s.mode !== S.mode) return false;
    if (S.hasPlayers && !(s.players > 0)) return false;
    if (S.notFull && s.max_players && s.players >= s.max_players) return false;
    // C017: server rules, as each server advertises them (none advertised = standard).
    const rules = s.mods && s.mods.advertised ? s.mods.mode : 'vanilla';
    if (S.rules === 'standard' && rules !== 'vanilla') return false;
    if (S.rules === 'roleplay' && ![s.mode, ...(s.tags || [])].some((x) => /role ?play|\brp\b/i.test(String(x || '')))) return false;
    if (S.rules === 'approved' && rules !== 'approved') return false;
    if (S.rules === 'freeroam' && rules !== 'freeroam' && rules !== 'custom') return false;
    if (S.rules === 'developer' && rules !== 'developer') return false;
    if (!q) return true;
    return [s.name, s.mode, s.region, s.address, s.description, ...(s.tags || [])].some((x) => String(x || '').toLowerCase().includes(q));
  });
  if (S.view === 'recent') return list.sort((a, b) => a.recent - b.recent);
  const { key, asc } = S.sort;
  const val = (s) => key === 'name' ? s.name.toLowerCase() : key === 'ping' ? (s.ping_ms ?? 99999) : (s.players ?? -1);
  // Ties (e.g. every server at 0 players) always fall back to the name, A to Z.
  const byName = (a, b) => a.name.localeCompare(b.name, undefined, { sensitivity: 'base', numeric: true });
  list.sort((a, b) => { const x = val(a), y = val(b); return (x < y ? -1 : x > y ? 1 : 0) * (asc ? 1 : -1) || byName(a, b); });
  return list;
}
function renderServers() {
  const page = $('#page-servers');
  const servers = all();
  const regions = [...new Set(servers.map((s) => s.region).filter(Boolean))].sort();
  const modes = [...new Set(servers.map((s) => s.mode).filter(Boolean))].sort();
  const search = h('input', { type: 'search', id: 'search', placeholder: 'Search servers', value: S.search, 'aria-label': 'Search servers' });
  search.addEventListener('input', () => { S.search = search.value; renderServerRows(); });
  const sel = (id, value, options, label, on) => {
    const s = h('select', { id, 'aria-label': label }, h('option', { value: '' }, label), options.map((o) => h('option', { value: o }, o)));
    s.value = value;
    s.addEventListener('change', () => { on(s.value); renderServerRows(); });
    return s;
  };
  const chip = (label, key) => h('button', { class: 'chip-toggle', 'aria-pressed': S[key] ? 'true' : 'false', onclick: () => { S[key] = !S[key]; renderServers(); } }, label);
  const seg = h('div', { class: 'seg', role: 'group', 'aria-label': 'Show' }, [['all', 'All'], ['favourites', 'Favourites'], ['recent', 'Recent']].map(([v, l]) =>
    h('button', { 'aria-pressed': S.view === v ? 'true' : 'false', onclick: () => { S.view = v; renderServers(); } }, l)));
  fill(page, 
    h('div', { class: 'page-head' }, h('h1', {}, 'Servers'), h('span', { class: 'count', id: 'count' }), h('span', { class: 'spacer' }),
      h('button', { class: 'btn quiet', title: 'Check every server again', onclick: () => quiet(act('launcher.refresh')), html: ICON.refresh + '<span>Refresh</span>' }),
      h('button', { class: 'btn', onclick: () => { S.adding = !S.adding; renderServers(); }, html: ICON.plus + '<span>Add server</span>' })),
    ...(S.adding ? [addForm()] : []),
    h('div', { class: 'toolbar' },
      h('div', { class: 'search', html: ICON.search }, search), seg,
      regions.length > 1 ? sel('region', S.region, regions, 'All regions', (v) => (S.region = v)) : null,
      modes.length > 1 ? sel('mode', S.mode, modes, 'All modes', (v) => (S.mode = v)) : null,
      (() => {
        const r = h('select', { id: 'rules', 'aria-label': 'Server rules' }, [['', 'Any rules'], ['standard', 'Standard'], ['roleplay', 'Roleplay'], ['approved', 'Approved mods'], ['freeroam', 'Modded freeroam'], ['developer', 'Developer testing']].map(([v, l]) => h('option', { value: v }, l)));
        r.value = S.rules;
        r.addEventListener('change', () => { S.rules = r.value; renderServerRows(); });
        return r;
      })(),
      chip('Has players', 'hasPlayers'), chip('Not full', 'notFull')),
    h('div', { id: 'server-list' }),
    h('div', { class: 'status-line', id: 'dir-status' }));
  renderServerRows();
}
function renderServerRows() {
  const box = $('#server-list');
  if (!box) return;
  const list = filtered();
  $('#count').textContent = list.length + (list.length === 1 ? ' server' : ' servers');
  const any = all().length > 0;
  fill(box, list.length ? serverList(list)
    : any ? h('div', { class: 'list-empty' }, h('b', {}, 'No matches'), 'No servers match these filters.')
    : directoryEmpty());
  const d = S.directory;
  const st = $('#dir-status');
  fill(st, ...(d.state === 'ok'
    ? [h('i', { class: 'dot good' }), 'Server directory: ' + d.count + ' listed · updated ' + fmtTime(d.fetched_at)]
    : d.state === 'error' ? [h('i', { class: 'dot bad' }), 'Server directory unavailable: ' + d.message]
    : d.state === 'loading' ? [h('i', { class: 'dot busy' }), 'Loading the server directory…']
    : ['No server directory configured']),
  dev() && all().some((s) => s.source === 'dev') ? h('span', {}, '· Sample listings are invented for development and cannot be joined.') : null);
}
function addForm(direct = false) {
  const editing = direct ? S.savedEdit : null;
  const name = h('input', { type:'text', id:'add-name', value:editing?.name || '', placeholder:'Optional', maxlength:64 });
  const host = h('input', { type: 'text', id: 'add-host', placeholder: S.runtimePackage ? '192.168.1.20' : 'play.example.org or 192.168.1.20', maxlength: 253, style: 'width:260px' });
  const port = h('input', { type: 'number', id: 'add-port', value: 30122, min: 1, max: 65535 });
  const pin = h('input', { type: 'text', placeholder: 'sha256/…', maxlength: 52, spellcheck: 'false' });
  if (editing) {host.value=editing.host; port.value=editing.port; host.readOnly=true; port.readOnly=true;}
  const submit = async () => {
    const r = await act('launcher.add_server', { name: name.value.trim(), host: host.value.trim(), port: Number(port.value), trusted_pin: pin.value.trim() }, editing ? 'Saved name updated' : 'Server added to favourites');
    S.savedEdit = null;
    S.adding = false;
    await reload();
    if (direct && !editing) await join(r.id); else openDetails(r.id);
  };
  host.addEventListener('keydown', (e) => { if (e.key === 'Enter') quiet(submit()); });
  return h('div', { class: 'add-form' },
    h('label', { class: 'field' }, 'Address', host),
    h('label', { class: 'field' }, 'Port', port),
    S.runtimePackage ? h('label', { class: 'field' }, 'TLS key from server owner', pin) : null,
    h('label', { class: 'field' }, 'Name', name),
    h('button', { class: 'btn primary', onclick: () => quiet(submit()) }, editing ? 'Save name' : direct ? 'Save and connect' : 'Add server'),
    direct ? null : h('button', { class: 'btn quiet', onclick: () => { S.adding = false; renderServers(); } }, 'Cancel'));
}

// ---- details --------------------------------------------------------------------------------
function openDetails(id) {
  S.selected = id;
  quiet(msix.request('launcher.query', { id })); // fresh status while the panel is open
  const pre = activeModPreset();
  if (pre) quiet(msix.request('launcher.mods', { action: 'check', server: id, install: S.install.active || undefined }).then((c) => { S.modCheck.set(id, c); renderDetails(); }));
  renderDetails();
  refreshLists();
}
function closeDetails() {
  S.selected = null;
  renderDetails();
  refreshLists();
}
function renderDetails() {
  const d = $('#details');
  const s = S.servers.get(S.selected);
  if (!s) { d.hidden = true; return; }
  d.hidden = false;
  const c = S.connection;
  const fact = (k, v) => [h('dt', {}, k), h('dd', {}, v)];
  fill(d, 
    h('div', { class: 'd-top' }, h('button', { class: 'icon-btn', 'aria-label': 'Close details', html: ICON.close, onclick: closeDetails })),
    h('div', { class: 'd-body' },
      h('h2', {}, s.name),
      s.address ? h('div', { class: 'd-addr' }, s.address) : null,
      h('div', { class: 'd-tags' }, sourceTag(s), (s.tags || []).map((t) => h('span', { class: 'tag', title:'Operator label' }, '#' + t))),
      s.description ? h('p', { class: 'd-desc' }, s.description) : null,
      h('dl', { class: 'facts' },
        fact('Players', s.players == null ? '—' : s.players + (s.max_players ? ' / ' + s.max_players : '')),
        fact('Ping', s.ping_ms == null ? (s.reach === 'offline' ? 'Offline' : s.reach === 'checking' ? 'Checking…' : '—') : s.ping_ms + ' ms'),
        s.mode ? fact('Mode', s.mode) : null,
        s.region ? fact('Region', s.region) : null,
        s.version ? fact('Version', s.version) : null,
        s.gameplay ? fact('Sign-in', accountSignInText(s)) : null,
        s.requires && s.requires.length ? fact('Requires', s.requires.join(', ')) : null,
        s.hosts && s.hosts.length ? fact('Hosts', hostFamilies(s.hosts)) : null,
        fact('Mods', h('span', { id: 'detail-rules' }, policyLabel(s) + (s.mods && s.mods.advertised ? '' : ' (not advertised)'))),
        s.tls ? fact('Security', s.tls === 'off' ? 'Not encrypted' : c.pin_changed === s.id ? 'Key changed: not trusted' : s.pinned ? 'Encrypted, known key' : 'Encrypted (key remembered when you join)') : null),
      s.compat && s.compat.reasons && s.compat.reasons.length ? h('div', { class: 'note' + (s.compat.state === 'incompatible' ? ' bad' : ''), id: 'detail-compat' },
        s.compat.reasons.join(' '), ' The server makes the final decision when you join.') : null,
      modsNote(s),
      s.source === 'dev' ? h('div', { class: 'note' }, 'Sample listing: invented to try the browser in developer mode. There is no server behind it.') : null,
      s.source === 'local' && !S.local.running ? h('div', { class: 'note' }, 'The test server is not running. Start it on the Developer page.') : null,
      here(s) && c.state === 'connected' ? h('div', { class: 'note good' }, 'You are on this server. Joined in ' + c.join_ms + ' ms.' + (c.login ? ' ' + c.login : '')) : null,
      S.connection.server_id === s.id && c.state === 'failed' ? h('div', { class: 'note bad' }, c.last_error,
        c.pin_changed === s.id ? h('div', { style: 'margin-top:8px' }, h('button', { class: 'btn small', onclick: () => quiet(act('launcher.trust_pin', { id: s.id }, 'New key trusted')) }, 'Trust the new key')) : null) : null),
    h('div', { class: 'd-foot' },
      here(s) ? h('button', { class: 'btn danger', onclick: () => quiet(leave()) }, c.state === 'disconnecting' ? 'Leaving…' : 'Leave server')
        : h('button', { class: 'btn primary', id: 'detail-join', disabled: !s.connectable || busy() || (S.runtimePackage && checking(activeInstall())) || (s.compat && s.compat.state === 'incompatible'), onclick: () => quiet(join(s.id)) },
            !s.connectable ? (s.source === 'dev' ? 'Sample listing' : 'Listing only') : busy() ? 'Playing elsewhere' : s.compat && s.compat.state === 'incompatible' ? 'Not compatible' : 'Join server'),
      h('button', { class: 'icon-btn star', 'aria-pressed': s.favourite ? 'true' : 'false', title: 'Favourite', 'aria-label': 'Favourite', html: ICON.star, onclick: () => quiet(toggleFav(s)) }),
      s.source === 'custom' ? hostButton('Rename',() => {
        closeDetails(); S.savedEdit = s; S.savedTab = 'direct'; go('favourites');
      }) : null,
      s.source === 'custom' ? h('button', { class: 'btn quiet', onclick: async () => { await act('launcher.remove_server', { id: s.id }, 'Server removed'); closeDetails(); await reload(); } }, 'Remove') : null));
}

// ---- favourites -----------------------------------------------------------------------------
function renderFavourites() {
  const selected = S.savedTab || 'favourites';
  const buttons = [['favourites', 'Favourites'], ['recent', 'Recently played'], ['direct', 'Direct connect']];
  const tabs = h('div', { class: 'seg', role: 'group', 'aria-label': 'Saved server views' }, buttons.map(([id, name]) =>
    h('button', { 'aria-pressed': String(selected === id), onclick: () => { S.savedTab = id; S.savedEdit = null; renderFavourites(); } }, name)),
    h('button', { onclick: () => go('hosting') }, 'My servers'));
  const list = selected === 'recent' ? all().filter(s => s.recent != null).sort((a,b) => a.recent - b.recent)
      : all().filter(s => s.favourite).sort((a,b) => a.name.localeCompare(b.name));
  const last = S.servers.get(S.lastServer);
  fill($('#page-favourites'), h('div', {class:'page-head'}, h('h1', {}, 'Saved Servers'),
    last ? h('button', {class:'btn', disabled:busy(), onclick:() => quiet(join(last.id))}, 'Reconnect to ' + last.name) : null), tabs,
    selected === 'direct' ? addForm(true) : list.length ? serverList(list, {head:false})
      : h('p', {class:'list-empty'}, selected === 'recent' ? 'Your next successful connection will appear here.' : 'Star a server to save it here.'));
}

// ---- local and dedicated hosting ------------------------------------------------------------
// online: the SixM Online freeroam preset (its resources, vehicles and UI) as a community realm. The
// earlier templates keep their hand-picked resources.
const WORLD_TEMPLATES = [['online','SixM Online freeroam'],['freeroam','Basic freeroam'],['private','Private world'],['sandbox','Sandbox'],['empty','Empty developer server']];
const templateLabel = (id) => (WORLD_TEMPLATES.find(([v]) => v === id) || [id, id])[1];
const worldUI = { tab:'local', loaded:false, pending:false, worlds:[], error:'', editing:null, deleting:null };
const worldCall = request => msix.request('launcher.manage_world', request, {timeout:130000});
function hostButton(text, action, disabled = false, primary = false) {
  return h('button', {class: primary ? 'btn primary' : 'btn', disabled, onclick:action}, text);
}
async function loadWorlds() {
  if (worldUI.pending) return;
  worldUI.pending = true;
  worldUI.error = '';
  renderHosting();
  try {
    const response = await worldCall({action:'list'});
    if (!Array.isArray(response.worlds)) throw new Error('Invalid saved-world list.');
    worldUI.worlds = response.worlds;
    worldUI.loaded = true;
  } catch (err) {
    worldUI.error = err.message || 'Could not read saved worlds.';
    worldUI.loaded = false;
  } finally { worldUI.pending = false; renderHosting(); }
}
async function worldAction(request) {
  if (worldUI.pending) return;
  worldUI.pending = true;
  worldUI.error = '';
  renderHosting();
  try {
    const response = await worldCall(request);
    if (request.action === 'join') {
      const server = response.server;
      if (!server || !server.id) throw new Error('Could not verify the local server.');
      S.servers.set(server.id, server);
      if (!S.order.includes(server.id)) S.order.push(server.id);
      await join(server.id);
    }
    worldUI.editing = null;
    worldUI.deleting = null;
  } catch (err) {
    worldUI.error = err.message || 'World operation failed.';
    worldUI.pending = false;
    renderHosting();
    return;
  }
  worldUI.pending = false;
  await loadWorlds();
}
// The F8 mod menu (SixM Menu) on players' games: gameplay.toml [menu], written by the launcher (menu_policy.cpp).
// Edits a MenuPolicy model in place and redraws only itself, so the rest of the form keeps what was typed.
function menuPolicyCard(model, world) {
  const P = MenuPolicy;
  const box = h('section', {class:'menu-card', id:'menu-card', 'aria-labelledby':'menu-card-title'});
  const extra = []; // custom roles typed here but not used yet
  const btn = (label, pressed, onclick, attrs = {}) => h('button', {type:'button', 'aria-pressed':String(pressed), onclick, ...attrs}, label);
  // Role chips: operator roles, custom roles in use, and a field to add one. Changes `list` in place.
  function roleChips(list, label) {
    const input = h('input', {type:'text', maxlength:32, placeholder:'Custom role', 'aria-label':'Add a custom role for ' + label, spellcheck:'false'});
    const add = () => {
      const r = P.parseRole(input.value);
      if (r.error) { toast(r.error, 'bad'); input.focus(); return; }
      if (!list.includes(r.name) && !P.toggleRole(list, r.name)) { toast('At most ' + P.MAX_ROLES + ' roles.', 'bad'); return; }
      if (!extra.includes(r.name)) extra.push(r.name);
      draw();
    };
    input.addEventListener('keydown', (e) => { if (e.key === 'Enter') { e.preventDefault(); add(); } });
    return h('div', {class:'menu-roles', role:'group', 'aria-label':label},
      P.knownRoles(model, extra).map((r) => btn(r, list.includes(r), () => { P.toggleRole(list, r); draw(); },
        {class:'chip-toggle' + (P.OPERATOR_ROLES.includes(r) ? '' : ' custom')})),
      h('span', {class:'menu-add'}, input, h('button', {type:'button', class:'btn small', onclick:add}, 'Add')));
  }
  function draw() {
    const locked = !!world.menuError;
    const off = model.mode === 'off';
    const problem = locked ? '' : P.validate(model);
    const features = h('div', {class:'menu-features' + (off ? ' off' : ''), 'aria-disabled':String(off)},
      P.FEATURES.map((f) => {
        const rule = model.features[f.id];
        return h('div', {class:'menu-feature rule-' + rule.rule, 'data-feature':f.id},
          h('div', {class:'mf-text'}, h('b', {}, f.label), h('small', {}, f.help)),
          h('div', {class:'seg mf-rule', role:'group', 'aria-label':f.label},
            P.RULES.map(([v, label]) => btn(label, rule.rule === v, () => { rule.rule = v; draw(); }))),
          rule.rule === 'roles' ? roleChips(rule.roles, f.label + ' roles') : null);
      }));
    if (off) features.inert = true;
    fill(box,
      h('div', {class:'menu-head'}, h('h3', {id:'menu-card-title'}, 'Mod menu'), h('span', {class:'tag'}, 'F8')),
      h('p', {class:'menu-help'}, 'The F8 menu on players’ games. The server also refuses blocked vehicle spawns, teleports, heals and spectating, so a modified game can’t get round it.'),
      locked ? h('p', {class:'notice bad', role:'alert'}, world.menuError) : null,
      world.menuPending && !locked ? h('p', {class:'menu-note'}, 'Saved. The world applies these settings the first time it starts.') : null,
      h('div', {class:'seg menu-mode', role:'group', 'aria-label':'Who can open the mod menu'},
        P.MODES.map(([v, label]) => btn(label, model.mode === v, () => { model.mode = v; draw(); }, {disabled:locked}))),
      model.mode === 'roles' && !locked ? h('div', {class:'menu-who'}, h('small', {}, 'Players holding one of these roles can open the menu. Owner includes admin, admin includes moderator, and every operator role includes viewer.'),
        roleChips(model.roles, 'Roles that can open the menu')) : null,
      off ? h('p', {class:'menu-note'}, 'Nobody can open the mod menu. The feature list below applies again when you turn it back on.') : null,
      locked ? null : features,
      problem ? h('p', {class:'menu-problem', role:'status'}, problem) : null);
  }
  draw();
  return box;
}
function worldEditor(world) {
  const updating = !!world.id;
  const text = (value, limit) => h('input', {type:'text', value:value || '', maxlength:limit});
  const select = (items, current) => h('select', {}, items.map(([value,label]) =>
    h('option', {value, selected:value === current}, label)));
  const name = text(world.name, 64), description = text(world.description, 240);
  name.required = true;
  const max = h('input', {type:'number', required:true, min:1, max:64, value:world.maxPlayers || 8});
  const port = h('input', {type:'number', required:true, min:1024, max:65535, value:world.port || 30122});
  const template = select(WORLD_TEMPLATES, world.template || 'online');
  const network = select([['loopback','Only this PC'],['lan','Listen on LAN interfaces']], world.network || 'loopback');
  const persistent = h('input', {type:'checkbox', checked:world.persistent !== false});
  const resourceIds = ['gameplay.characters','gameplay.lifecycle','sandbox.freeroam'];
  const resourceInputs = resourceIds.map(() => h('input',{type:'checkbox'}));
  function showResources(ids) { resourceInputs.forEach((input,i) => {input.checked=ids.includes(resourceIds[i]);}); }
  const defaultResources = () => template.value === 'empty' ? [] : resourceIds.slice(0, template.value === 'sandbox' ? 3 : 2);
  const presetNote = h('p', {}, 'Resources, permissions, vehicles and interface come from the SixM Online preset. The world is a community realm: it has its own characters and money, and official RP stays off. Personal vehicles (F8) are available.');
  const resourceSet = h('fieldset',{},h('legend',{},'Approved resources'),resourceIds.map((id,i) => h('label',{},resourceInputs[i], ' ' + id)));
  const showTemplate = () => { const online = template.value === 'online'; resourceSet.hidden = online; presetNote.hidden = !online; };
  template.addEventListener('change', () => { showResources(defaultResources()); showTemplate(); });
  showResources(world.resources || defaultResources());
  showTemplate();
  const field = (title, node) => h('label', {class:'field'}, title, node);
  const menu = MenuPolicy.normalize(world.menu);
  const form = h('form', {class:'host-form'}, field('World name',name), field('Description',description),
    field('Maximum players',max), field('TCP port',port), field('Gamemode',template), field('Listen on',network),
    field('Keep world progress',persistent),
    resourceSet, presetNote, menuPolicyCard(menu, world),
    h('p', {}, 'Private listing · Marina spawn. SixM account sign-in is required. Password admission is unavailable.'),
    h('p', {}, 'LAN listening allows connections from reachable devices. Internet access depends on your firewall and port forwarding. Carrier-grade NAT can prevent inbound connections.'),
    h('button', {class:'btn primary', type:'submit'}, updating ? 'Save changes' : 'Create world'),
    h('button', {class:'btn', type:'button', onclick:() => {worldUI.editing=null; renderHosting();}}, 'Cancel'));
  form.addEventListener('submit', e => {
    e.preventDefault();
    const settings = {name:name.value.trim(), description:description.value.trim(), maxPlayers:Number(max.value),
      port:Number(port.value), template:template.value, network:network.value, visibility:'private', spawn:'marina',
      persistent:persistent.checked, resources:template.value === 'online' ? [] : resourceIds.filter((_,i) => resourceInputs[i].checked)};
    if (!settings.name) { name.focus(); return; }
    if (!world.menuError) {
      const problem = MenuPolicy.validate(menu);
      if (problem) { toast(problem, 'bad'); $('#menu-card')?.scrollIntoView({block:'nearest'}); return; }
      settings.menu = MenuPolicy.toSettings(menu);
    }
    worldUI.editing = {...world,...settings,menu:settings.menu || world.menu};
    quiet(worldAction(updating ? {action:'configure', id:world.id, settings} : {action:'create',settings}));
  });
  return form;
}
function worldCard(world) {
  const action = type => () => quiet(worldAction({action:type, id:world.id}));
  const del = worldUI.deleting === world.id;
  const confirm = del ? h('input', {type:'text', maxlength:64, 'aria-label':'Confirm world name'}) : null;
  return h('section', {class:'host-card'}, h('div', {class:'page-head'}, h('h2', {}, world.name),
    h('span', {class:'tag'},world.running ? 'Running' : 'Stopped')),
    world.description ? h('p', {},world.description) : null,
    h('p', {}, templateLabel(world.template) + ' · TCP ' + world.port + ' · ' + (world.network === 'lan' ? 'LAN' : 'Only this PC') + ' · ' + world.maxPlayers + ' slots'),
    h('p', {class:'menu-summary'}, world.menuError ? 'Mod menu: edit gameplay.toml by hand (' + world.menuError + ')' : MenuPolicy.summary(MenuPolicy.normalize(world.menu))),
    world.network === 'lan' && world.running ? h('p', {}, 'Give friends your LAN IPv4 address, port ' + world.port + ' and this server key: ', h('code', {},world.fingerprint || 'unavailable')) : null,
    h('div', {class:'host-controls'}, hostButton('Start',action('start'),world.running),hostButton('Stop',action('stop'),!world.running),
      hostButton('Restart',action('restart'),!world.running),hostButton('Join',action('join'),!world.running || busy(),true),
      hostButton('Configure',() => {worldUI.editing=world; renderHosting();},world.running),hostButton('Backup',action('backup'),world.running),
      hostButton('Delete',() => {worldUI.deleting=world.id; renderHosting();},world.running)),
    del ? h('div', {class:'add-form'}, h('label',{class:'field'}, 'Type the exact world name to archive it',confirm),
      hostButton('Confirm deletion', () => {if (confirm.value === world.name) quiet(worldAction({action:'delete',id:world.id,confirmName:confirm.value})); else toast('Enter the exact world name.', 'bad');}),
      hostButton('Cancel',() => {worldUI.deleting=null; renderHosting();})) : null);
}
function renderHosting() {
  const page = $('#page-hosting');
  if (S.page !== 'hosting' || !page) return;
  const tabs = h('div',{class:'seg'}, [['local','Host locally'],['dedicated','Dedicated server']].map(([tab,label]) =>
    h('button',{'aria-pressed':String(tab === worldUI.tab), onclick:() => {worldUI.tab=tab; renderHosting();}},label)));
  let content;
  if (worldUI.tab === 'dedicated') {
    content = h('section',{class:'host-card'},h('h2',{},'Standalone dedicated server'),
      h('p',{},'Runs without the game, on Windows, Linux or Pterodactyl. Players join it through Direct connect. ', learnMore('hosting', 'Setup guide')),
      hostButton('Direct connect',() => {S.savedTab='direct'; go('favourites');}));
  } else if (worldUI.pending) {
    content = h('p', {role:'status'},'Checking the local hosting component…');
  } else if (worldUI.editing) {
    content = worldEditor(worldUI.editing);
  } else {
    content = [h('div',{class:'page-head'}, h('h2',{},'My servers'),hostButton('Refresh',() => quiet(loadWorlds())),
      hostButton('Create world',() => {worldUI.editing={}; renderHosting();},!worldUI.loaded,true)),
      worldUI.worlds.map(worldCard),worldUI.loaded && !worldUI.worlds.length ? h('p',{},'No worlds saved on this PC.') : null];
  }
  fill(page,h('div',{class:'page-head'},h('h1',{},'Host a Server')),tabs,
    worldUI.error ? h('p',{class:'notice bad',role:'alert'},worldUI.error) : null,content);
}

// ---- settings -------------------------------------------------------------------------------
async function saveSetting(patch, okText = 'Saved') {
  try {
    apply(await msix.request('launcher.settings', patch));
    if (okText) toast(okText, 'good');
  } catch (e) {
    toast(e.message, 'bad');
  }
  render();
}
function settingRow(title, text, ...controls) {
  return h('div', { class: 'setting' }, h('div', { class: 's-text' }, h('b', {}, title), text ? h('small', {}, text) : null), h('div', { class: 's-ctl' }, controls));
}
function toggle(key, label) {
  const i = h('input', { type: 'checkbox', checked: !!S.settings[key], id: 'set-' + key, 'aria-label': label });
  i.addEventListener('change', () => saveSetting({ [key]: i.checked }));
  return h('span', { class: 'switch' }, i, h('i'));
}
function textSetting(key, placeholder, cls, type = 'text') {
  const i = h('input', { type, id: 'set-' + key, value: S.settings[key] || '', placeholder, class: cls, spellcheck: 'false' });
  i.addEventListener('change', () => saveSetting({ [key]: i.value.trim() }));
  return i;
}
function numberSetting(key, label, min, max) {
  const i = h('input', { type: 'number', id: 'set-' + key, value: S.settings[key], min, max, 'aria-label': label });
  i.addEventListener('change', () => { const v = Math.round(Number(i.value)); if (v >= min && v <= max) saveSetting({ [key]: v }); else toast(label + ' must be ' + min + '–' + max, 'bad'); });
  return i;
}
async function exportDiagnostics() {
  const r = await act('launcher.diagnostics_export');
  if (r.exported) toast('Diagnostic report saved: ' + r.exported, 'good');
  return r;
}
// "Learn more": one of SixM's own pages (launcher.open_docs keeps the list).
// Settings > Automatic updates: what the update agent last reported (it said "On" whatever happened).
function updateState() {
  const u = S.update || {}, a = u.agent, at = a && a.ok_at ? new Date(a.ok_at) : null;
  const when = at && !Number.isNaN(at.getTime()) ? at.toLocaleString([], { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' }) : '';
  if (u.show) return 'SixM ' + u.version + ' is ready';
  if (!a) return 'On';
  if (a.state === 'failed') return h('span', {}, 'Last check failed' + (when ? ', last good one ' + when : '') + ' ', h('button', { class: 'link-btn', onclick: () => quiet(act('launcher.open_download', {})) }, 'Get SixM from ' + S.service.site));
  if (a.state === 'downloading') return 'Downloading SixM ' + a.newest;
  if (a.state === 'ready' || a.state === 'waiting') return 'SixM ' + a.newest + ' installs when you close SixM';
  return 'Up to date' + (when ? ', checked ' + when : '');
}
const learnMore = (topic, label = 'Learn more') => h('button', { class: 'link-btn learn', onclick: () => quiet(act('launcher.open_docs', { topic })) }, label);
// Settings > Storage: where SixM keeps its prepared copies (about 1 GB each). Paste a folder or Browse, then Move.
function storageSetting() {
  const st = S.storage;
  if (!st) { quiet(loadStorage()); return null; }
  const dir = h('input', { type: 'text', id: 'storage-dir', value: st.pick || '', placeholder: 'Paste a folder, for example D:\\Games', 'aria-label': 'New folder for prepared copies', spellcheck: 'false', disabled: st.moving });
  dir.addEventListener('input', () => {
    st.pick = dir.value;
    $('#storage-move').disabled = st.moving || !st.pick.trim();
  });
  const move = async (args) => {
    try { S.storage = await msix.request('launcher.storage', args); toast('Moving your prepared copies… Play waits until it is done.'); }
    catch (e) { toast(e.message || String(e), 'bad'); }
    render();
  };
  return h('div', { class: 'setting stack' },
    h('div', { class: 's-text' }, h('b', {}, 'Storage'),
      h('small', {}, st.moving ? 'Moving your prepared copies… Play and Prepare wait until it is done.'
        : 'SixM’s prepared copies (about 1 GB each) are in ' + st.dir + '. To move them, paste or choose a folder; SixM makes a “SixM Prepared” folder inside it.')),
    h('div', { class: 'path-row' }, dir,
      h('button', { class: 'btn', disabled: st.moving, onclick: async () => { const r = await act('launcher.pick_folder', { purpose: 'storage' }); if (r.path) { st.pick = r.path; render(); } } }, 'Browse…'),
      h('button', { class: 'btn', id: 'storage-move', disabled: st.moving || !(st.pick || '').trim(), onclick: () => move({ action: 'move', dir: st.pick.trim() }) }, 'Move'),
      st.custom ? h('button', { class: 'btn quiet', disabled: st.moving, onclick: () => move({ action: 'reset' }) }, 'Move back to default') : null));
}
async function loadStorage() {
  try { S.storage = await msix.request('launcher.storage', { action: 'state' }); } catch (e) { S.storage = null; return; }
  if (S.page === 'settings') render();
}
async function openStorage() {
  if (!S.storage) await loadStorage();
  if (S.page !== 'installations') return;
  if (!S.storage) return toast('Could not open storage settings. Try again.', 'bad');
  go('settings');
  const dir = $('#storage-dir');
  if (dir) {
    dir.scrollIntoView({ block: 'center' });
    if (!dir.disabled) dir.focus({ preventScroll: true });
  }
}
msix.on('launcher.storage', (s) => {
  const pick = S.storage && !s.moving && !s.error ? '' : (S.storage || {}).pick;
  S.storage = { ...s, pick };
  if (s.error) toast(s.error, 'bad');
  else if (!s.moving) toast('Prepared copies are now in ' + s.dir, 'good');
  render();
});
// Settings: the launcher's own behaviour, grouped. Installations, Graphics and Controls have their own pages.
function renderSettings() {
  const st = S.settings;
  const path = h('input', { type: 'text', id: 'sixm-root', value: st.sixm_root, placeholder: 'C:\\…\\SixM\\out', 'aria-label': 'SixM folder', spellcheck: 'false' });
  path.addEventListener('change', () => saveSetting({ sixm_root: path.value.trim() }));
  const refresh = h('select', { id: 'set-refresh', 'aria-label': 'Refresh' }, [[0, 'Manually'], [15, 'Every 15 s'], [30, 'Every 30 s'], [60, 'Every minute']].map(([v, l]) => h('option', { value: v }, l)));
  refresh.value = [0, 15, 30, 60].includes(st.refresh_seconds) ? st.refresh_seconds : 30;
  refresh.addEventListener('change', () => saveSetting({ refresh_seconds: Number(refresh.value) }));
  const language = h('select', { id: 'set-language', 'aria-label': 'Language' }, LANGUAGES.map(([v, l]) => h('option', { value: v }, l)));
  language.value = tr.language;
  language.addEventListener('change', () => saveSetting({ language: language.value }).then(() => { if (S.page === 'settings') $('#set-language').focus(); }));
  const rt = S.install.runtime || {};
  const signedIn = S.account.state === 'signed_in';
  fill($('#page-settings'), h('div', { class: 'narrow' },
    h('div', { class: 'page-head' }, h('h1', {}, 'Settings')),
    h('section', { class: 'group' }, h('h2', {}, 'Account'),
      settingRow(signedIn ? S.account.display_name : 'SixM account',
        signedIn ? 'ID ' + idHint(S.account.player_id) + ((S.account.saved || []).length > 1 ? ' · ' + S.account.saved.length + ' accounts on this PC' : '')
          : S.account.state === 'unavailable' ? 'Not available in this launcher.' : 'Not signed in.',
        h('button', { class: 'btn', onclick: () => go('account') }, signedIn ? 'Manage' : 'Sign in'))),
    h('section', { class: 'group' }, h('h2', {}, 'Game'),
      settingRow('Installations', 'Your host and game folders, Prepare and saves.', h('button', { class: 'btn', onclick: () => go('installations') }, 'Open')),
      settingRow('Graphics', 'Presets and the graphics card SixM uses.', h('button', { class: 'btn', onclick: () => go('graphics') }, 'Open')),
      settingRow('Controls', 'Chat, push to talk and SixM Menu keys.', h('button', { class: 'btn', onclick: () => go('controls') }, 'Open')),
      settingRow('Online tab on the map', 'Lists SixM places on the left of the game\'s map. Applies from your next Play.', toggle('map_tab', 'Online tab on the map')),
      storageSetting()),
    h('section', { class: 'group' }, h('h2', {}, 'Startup'),
      settingRow('Start with Windows', 'Waits in the tray and installs updates there.', toggle('start_with_windows', 'Start with Windows')),
      settingRow('Automatic updates', h('span', {}, 'Signed updates, with the last version kept. ', learnMore('getting-started')), h('span', { class: 'muted', id: 'update-state' }, updateState()))),
    h('section', { class: 'group' }, h('h2', {}, 'Launcher'),
      settingRow('Refresh player counts and ping', null, refresh),
      settingRow('Reduce motion', null, toggle('reduce_motion', 'Reduce motion')),
      LANGUAGE_ROW ? settingRow('Language', 'Español is machine translated: Play, Installations, Account, the questions before Join and the messages about them. The other pages stay English.', language) : null),
    h('section', { class: 'group' }, h('h2', {}, 'Privacy'),
      settingRow('Play reports', h('span', {}, 'How far each Play got and any error code. ', learnMore('privacy')), toggle('play_reports', 'Play reports')),
      settingRow('Discord status', 'Shows the server you play on. Applies from your next Play.', toggle('discord_presence', 'Discord status')),
      settingRow('Never download server content', 'Join every server without its sounds, textures and models. Servers that need them still ask.',
        toggle('stream_never', 'Never download server content')),
      settingRow('Hardware details', 'Read on this PC only, never sent.', h('span', { class: 'muted' }, 'Local only')),
      settingRow('Diagnostic report', 'A file to share when asking for help.',
        h('button', { class: 'btn', id: 'export-diagnostics', onclick: () => quiet(exportDiagnostics()) }, 'Export…'))),
    h('section', { class: 'group' }, h('h2', {}, 'Advanced'),
      S.runtimePackage ? null : h('div', { class: 'setting stack' },
        h('div', { class: 's-text' }, h('b', {}, 'SixM folder'), h('small', {}, 'Where SixM\u2019s programs are.')),
        h('div', { class: 'path-row' }, path,
          h('button', { class: 'btn', onclick: async () => { const r = await act('launcher.pick_folder'); if (r.path) saveSetting({ sixm_root: r.path }); } }, 'Browse…'),
          h('button', { class: 'btn quiet', onclick: async () => { const r = await act('launcher.detect_sixm'); if (r.path) saveSetting({ sixm_root: r.path }, 'SixM found'); else toast('SixM was not found next to the launcher.', 'bad'); } }, 'Detect')),
        h('div', { class: 'found' }, h('span', {}, h('i', { class: 'dot ' + (S.clientAvailable ? 'good' : 'bad') }), S.clientAvailable ? 'SixM client found' : 'SixM client not found'))),
      S.runtimePackage && S.runtimeProblem ? h('div', { class: 'setting stack', id: 'runtime-problem' },
        h('div', { class: 's-text' }, h('b', {}, 'SixM\u2019s files'), h('small', {}, S.runtimeProblem)),
        h('div', {}, repairButton())) : null,
      S.runtimePackage ? settingRow('Local communication', 'Windows events only; no network port is opened.', h('span', { class: 'muted' }, 'No port')) : null,
      settingRow('Developer mode', 'Shows the Developer page.', toggle('developer_mode', 'Developer mode'))),
    h('section', { class: 'group' }, h('h2', {}, 'About'),
      settingRow('SixM launcher', [rt.name, rt.protocol ? 'protocol ' + rt.protocol : '', rt.native ? 'runtime ' + rt.native : ''].filter(Boolean).join(' · ') || null,
        h('span', { class: 'muted num', id: 'launcher-version' }, (rt.launcher || '') + (rt.build ? ' (build ' + rt.build + ')' : ''))),
      S.service.website && settingRow('Help', h('span', {}, 'Guides and support on ' + S.service.site + '. ', learnMore('support', 'Get help')), null),
      S.service.source && settingRow('Like SixM?', 'A GitHub star helps players find it.',
        h('button', { class: 'btn small', id: 'star-github', onclick: () => quiet(act('launcher.open_github', {})) }, '\u2B50 Star on GitHub')))));
}

// ---- controls -------------------------------------------------------------------------------
// SixM's own keys, read from and written to the files the game-side programs read at start (controls.hpp). The game
// must be closed to change them. Keyboard keys are captured by pressing them; controller combinations by holding them.
// Push to talk also takes the DualSense mic button: the browser can't see it, so while the capture waits the launcher
// reads it from HID ('ps_mic', read only, for 1.5 s after each ask).
const PAD_BITS = [0x1000, 0x2000, 0x4000, 0x8000, 0x0100, 0x0200, 0x0400, 0x0800, 0x0020, 0x0010, 0x0040, 0x0080, 0x0001, 0x0002, 0x0004, 0x0008];
// Keys the game and SixM's pages keep: shown for reference, not changed here.
const FIXED_KEYS = [
  ['SixM pages', [['F2', 'Character'], ['F3', 'Inventory'], ['F4', 'Bank'], ['F5', 'HUD'], ['F6', 'Online menu']]],
  ['In game', [['E', 'Interact (doors, pool, golf)'], ['H', 'Furniture editor, in your home'], ['W A S D', 'Cancel an emote'], ['Enter', 'Send a chat message'], ['Esc', 'Close a page or chat']]],
  ['The game', [['Esc', 'Pause menu'], ['Backspace', 'Map'], ['Z', 'Look behind in a vehicle']]],
];
async function loadControls() {
  try { S.controls = await msix.request('launcher.controls', { action: 'state' }); }
  catch (e) { S.controls = { error: e.message || String(e) }; }
  if (S.page === 'controls') renderControls();
}
async function controlsCall(args, okText) {
  try {
    S.controls = await msix.request('launcher.controls', args);
    if (okText) toast(okText, 'good');
  } catch (e) {
    if (e.code === 'conflict' && !args.swap) {
      if (await modal({ title: 'Swap keys?', text: e.message + ' Swap them?', ok: 'Swap' })) return controlsCall({ ...args, swap: true }, okText);
    } else toast(e.message || String(e), 'bad');
  }
  renderControls();
}
// Windows virtual-key code of a browser key event (keyCode is the Windows code in WebView2); left and right modifiers by location.
function vkOf(e) {
  if (e.keyCode === 16) return e.location === 2 ? 0xA1 : 0xA0;
  if (e.keyCode === 17) return e.location === 2 ? 0xA3 : 0xA2;
  if (e.keyCode === 18) return e.location === 2 ? 0xA5 : 0xA4;
  return e.keyCode;
}
function captureKey(a) {
  S.capture = { id: a.id, pad: false };
  renderControls();
  const mouse = { 1: 0x04, 3: 0x05, 4: 0x06 };
  const done = (vk) => {
    document.removeEventListener('keydown', onKey, true);
    document.removeEventListener('mousedown', onMouse, true);
    S.capture = null;
    if (vk == null) return renderControls();
    quiet(controlsCall({ action: 'set', id: a.id, key: vk }, a.label + ': ' + keyLabel(vk)));
  };
  const onKey = (e) => { e.preventDefault(); e.stopPropagation(); done(e.key === 'Escape' ? null : vkOf(e)); };
  // Push to talk may use the middle and side mouse buttons.
  const onMouse = (e) => { if (a.keys === 'any' && mouse[e.button]) { e.preventDefault(); e.stopPropagation(); done(mouse[e.button]); } else if (!e.target.closest('.keycap.capturing')) done(null); };
  document.addEventListener('keydown', onKey, true);
  document.addEventListener('mousedown', onMouse, true);
}
// Hold one or two buttons (two for SixM Menu hotkeys); the combination is taken when they are let go. Push to talk:
// a press of the DualSense mic button binds that instead.
function capturePad(a) {
  const capture = { id: a.id, pad: true };
  S.capture = capture;
  renderControls();
  let held = 0, device = null;
  const ready = new Set();
  let mic = null;  // the launcher's last answer about the mic button
  const t0 = performance.now();
  const watchMic = async () => {
    let base = null;
    while (S.capture === capture) {
      try { mic = await msix.request('launcher.controls', { action: 'ps_mic' }); } catch { return; }
      if (S.capture !== capture) return;
      if (base === null) base = mic.presses;  // a press already under way when the capture opened doesn't count
      else if (mic.presses !== base) {
        S.capture = null;
        return quiet(controlsCall({ action: 'set', id: a.id, ps_mic: true }, a.label + ': PS Mic button'));
      }
      await wait(100);
    }
  };
  if (a.has_ps_mic) quiet(watchMic());
  const step = () => {
    if (S.capture !== capture) return;
    let present = false;
    for (const g of navigator.getGamepads ? navigator.getGamepads() : []) {
      if (!g || g.connected === false || g.mapping !== 'standard') continue;
      const key = g.index + '/' + g.id;
      if (device !== null && key !== device) continue;
      let now = 0;
      g.buttons.forEach((b, i) => { if (b.pressed && PAD_BITS[i]) now |= PAD_BITS[i]; });
      // The button used to start capture must be released first. Require
      // a simultaneous chord on one controller, never a union of devices.
      if (!ready.has(key)) { if (!now) ready.add(key); continue; }
      if (!held && !now) continue;
      device = key;
      present = true;
      if (now && (now | held) === now) held = now;
      if (now && (now & held) !== now) {
        S.capture = null;
        toast('Hold the buttons together, then release.', 'bad');
        return renderControls();
      }
      if (!now) {
        S.capture = null;
        return quiet(controlsCall({ action: 'set', id: a.id, pad: held }, a.label + ': ' + padLabel(held)));
      }
    }
    if (device !== null && !present) {
      S.capture = null;
      toast('Controller disconnected. Your binding is unchanged.', 'bad');
      return renderControls();
    }
    if (performance.now() - t0 > 8000) {
      S.capture = null;
      // Why the mic button may not have come through: a Bluetooth DualSense nothing has switched to full reports yet, or
      // a pad hidden (HidHide) or held by another program (DS4Windows' exclusive mode).
      const why = mic && mic.simple ? 'Your DualSense is on Bluetooth and is not sending its mic button yet: open Steam, or use a USB cable, and try again.'
        : mic && mic.blocked && !mic.pads ? 'Your DualSense is hidden or held by another program (HidHide, DS4Windows), so SixM can\'t read its mic button.'
        : 'No controller input. Connect a controller and try again.';
      toast(why, 'bad');
      return renderControls();
    }
    requestAnimationFrame(step);
  };
  requestAnimationFrame(step);
}
const keyLabel = (vk) => { const x = (S.controls.actions || []).find((a) => a.key === vk); return x ? x.key_name : 'key ' + vk; };
const PAD_NAMES = { 0x1000: 'A', 0x2000: 'B', 0x4000: 'X', 0x8000: 'Y', 0x0100: 'LB', 0x0200: 'RB', 0x0400: 'LT', 0x0800: 'RT', 0x0020: 'View', 0x0010: 'Menu', 0x0040: 'LS', 0x0080: 'RS', 0x0001: 'Up', 0x0002: 'Down', 0x0004: 'Left', 0x0008: 'Right' };
const padLabel = (bits) => Object.keys(PAD_NAMES).map(Number).filter((b) => bits & b).map((b) => PAD_NAMES[b]).join('+') || 'None';
function keycap(a, pad) {
  const c = S.controls;
  const capturing = S.capture && S.capture.id === a.id && S.capture.pad === pad;
  const value = pad ? a.pad || a.ps_mic : a.key;
  const clash = (c.conflicts || []).some((x) => x.pad === pad && (x.a === a.id || x.b === a.id));
  // pad_name: the combination, "PS Mic button", or both.
  const text = capturing ? (pad ? (a.has_ps_mic ? 'Hold buttons or PS Mic…' : 'Hold buttons…') : 'Press a key…') : value ? (pad ? a.pad_name : a.key_name) : 'None';
  return h('button', { class: 'keycap' + (capturing ? ' capturing' : '') + (value ? '' : ' empty') + (clash ? ' clash' : ''),
    disabled: c.locked || !a.available, 'aria-label': a.label + (pad ? ' controller' : ' key') + ': ' + text,
    title: clash ? 'Used twice' : pad ? (a.has_ps_mic ? 'Click, then hold the buttons on your controller, or press the DualSense mic button'
      : 'Click, then hold the buttons on your controller') : 'Click, then press a key',
    onclick: () => (capturing ? null : pad ? capturePad(a) : captureKey(a)) }, text);
}
function controlRow(a) {
  const c = S.controls;
  const changed = a.key !== a.default_key || (a.has_pad && a.pad !== a.default_pad) || !!a.ps_mic;
  let keyCtl;
  if (a.keys === 'page') {
    // The game passes only Y and Page Up to SixM's pages: a choice of two.
    keyCtl = h('div', { class: 'seg', role: 'group', 'aria-label': a.label }, [[0x59, 'Y'], [0x21, 'Page Up']].map(([vk, l]) =>
      h('button', { 'aria-pressed': String(a.key === vk), disabled: c.locked, onclick: () => a.key !== vk && quiet(controlsCall({ action: 'set', id: a.id, key: vk }, a.label + ': ' + l)) }, l)));
  } else keyCtl = keycap(a, false);
  return h('div', { class: 'control-row', 'data-control': a.id },
    h('span', { class: 'c-label' }, a.label),
    h('span', { class: 'c-key' }, keyCtl, a.available && !a.key_required && a.key && a.keys !== 'page'
      ? h('button', { class: 'c-clear', title: 'No key', 'aria-label': 'Clear ' + a.label, disabled: c.locked, onclick: () => quiet(controlsCall({ action: 'set', id: a.id, key: 0 }, a.label + ': no key')), html: ICON.close }) : null),
    h('span', { class: 'c-pad' }, a.has_pad ? keycap(a, true) : h('span', { class: 'muted' }, '—'),
      a.available && a.has_pad && (a.pad || a.ps_mic) && a.id !== 'menu' ? h('button', { class: 'c-clear', title: 'No combination', 'aria-label': 'Clear ' + a.label + ' controller', disabled: c.locked,
        onclick: () => quiet(controlsCall({ action: 'set', id: a.id, pad: 0 }, a.label + ': no controller combination')), html: ICON.close }) : null),
    h('span', { class: 'c-reset' }, changed ? h('button', { class: 'link', disabled: c.locked, onclick: () => quiet(controlsCall({ action: 'reset', id: a.id }, a.label + ': default')) }, 'Default') : null));
}
function renderControls() {
  const c = S.controls;
  const page = $('#page-controls');
  if (!c) { fill(page, h('div', { class: 'narrow' }, h('div', { class: 'page-head' }, h('h1', {}, 'Controls')))); return quiet(loadControls()); }
  if (c.error) return fill(page, h('div', { class: 'narrow' }, h('div', { class: 'page-head' }, h('h1', {}, 'Controls')), h('p', { class: 'muted' }, c.error)));
  const groups = [...new Set(c.actions.map((a) => a.group))];
  const menuMissing = !c.menu_copies;
  const clashes = (c.conflicts || []).length;
  fill(page, h('div', { class: 'narrow controls' },
    h('div', { class: 'page-head' }, h('h1', {}, 'Controls'), h('span', { class: 'spacer' }),
      h('button', { class: 'btn quiet', id: 'controls-reset', disabled: c.locked, onclick: async () => {
        if (await modal({ title: 'Reset all controls?', text: 'Every SixM key and controller combination goes back to its default.', ok: 'Reset' }))
          quiet(controlsCall({ action: 'reset' }, 'Controls reset'));
      } }, 'Reset all')),
    h('p', { class: 'lead muted' }, 'Select a key or controller combo to change it. Changes apply next launch.'),
    c.locked ? h('div', { class: 'c-notice warn', role: 'status' }, c.why) : null,
    clashes ? h('div', { class: 'c-notice bad', role: 'status' }, clashes === 1 ? 'Two controls share a key. Change one of them.' : clashes + ' pairs of controls share a key.') : null,
    groups.map((g) => h('section', { class: 'group' },
      h('div', { class: 'control-head' }, h('h2', {}, g), h('span', {}, 'Keyboard'), h('span', {}, 'Controller'), h('span')),
      g === 'SixM Menu' && menuMissing ? h('p', { class: 'muted small' }, 'Prepare an installation to change these.') : null,
      g === 'SixM Menu' ? h('p', { class: 'muted small' }, 'Default menu shortcut — R1 + D-pad left on PlayStation, RB + D-pad left on Xbox. Use the D-pad to move, Cross / A to select and Circle / B to go back.') : null,
      c.actions.filter((a) => a.group === g).map(controlRow))),
    h('section', { class: 'group' }, h('h2', {}, 'Fixed keys'),
      FIXED_KEYS.map(([title, rows]) => h('div', { class: 'fixed-keys' }, h('h3', {}, title),
        rows.map(([k, what]) => h('div', { class: 'fixed-row' }, h('span', { class: 'keycap static' }, k), h('span', { class: 'muted' }, what))))))));
}

// ---- shared: installations, presets, confirmation --------------------------------------------
const activeInstall = () => S.install.profiles.find((x) => x.id === S.install.active);
// The launcher looks at the chosen folders on its own thread (folder_checks.hpp): "checking" until the first answer, then
// found, missing or unreachable. An event brings the answer.
const checking = (p) => !!p && [p.multiplayer, p.host_report, p.game_report].some((x) => x && x.state === 'checking');
const folderAnswer = () => until(() => !checking(activeInstall()), 12000).catch(() => {});
const presets = () => (S.install.graphics && S.install.graphics.presets) || [];
const presetLabel = (id) => (presets().find((p) => p.id === id) || {}).name || 'Host defaults';
const MP_CLASS = { supported: 'supported', qualification: 'experimental', missing_dependencies: 'unsupported', unsupported_version: 'unsupported',
  unavailable: 'unsupported', unsupported: 'unsupported', unreachable: 'unsupported', checking: 'incomplete', setup: 'incomplete', setup_required: 'incomplete', diagnostic: 'incomplete' };
const mpBadge = (mp, id) => h('span', { class: 'compat ' + (MP_CLASS[mp.state] || 'incomplete'), title: tr.said(mp.reason), id }, tr.said(mp.label));
// SixM's release table names forks "rdna-1.4.0", "continued-1.1.1" and "lmb-0.8.1", and Prepare other ports "coroq-1.5.1" or
// "port-<name>-build-<hash>"; players read "VODKA RDNA 1.4.0" and so on.
const hostVersion = (v) => (v || '').replace(/^(?:port-.*?(?=build)|(?!amd-|build-)[a-z][a-z0-9]*-(?=\d|build))/, '');
const hostLine = (p) => p.host_label + (p.version ? ' ' + hostVersion(p.version) : '');
// The host families a server admits ("larp", "vodka"), named as players install them.
const HOST_FAMILY = { larp: 'LarpCity, larp-amd, Larp More Better', vodka: 'VODKA, Vodka Continued, VODKA RDNA' };
const hostFamilies = (list) => list.map((x) => HOST_FAMILY[x] || x).join(', ');
const fmtDate = (ms) => (ms ? new Date(ms).toLocaleString([], { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' }) : 'Never');
const fmtGiB = (b) => (b == null ? '—' : (b / 1073741824).toFixed(b >= 10737418240 ? 0 : 1) + ' GB');

// A small modal: resolves true when confirmed. `input` asks for text (resolves the text, or null).
function modal({ title, text, ok = 'OK', danger = false, input = null }) {
  return new Promise((resolve) => {
    const root = $('#modal-root');
    const field = input ? h('input', { type: 'text', value: input.value || '', maxlength: input.max || 40, 'aria-label': title }) : null;
    const done = (v) => { openDialog = null; fill(root); document.removeEventListener('keydown', key, true); resolve(v); };
    const key = (e) => { if (e.key === 'Escape') { e.stopPropagation(); done(input ? null : false); } if (e.key === 'Enter' && field) done(field.value.trim()); };
    dialogOpens(() => done(input ? null : false));
    document.addEventListener('keydown', key, true);
    fill(root, h('div', { class: 'modal-back', onclick: (e) => { if (e.target === e.currentTarget) done(input ? null : false); } },
      h('div', { class: 'modal', role: 'dialog', 'aria-modal': 'true', 'aria-label': title },
        h('h2', {}, title), text ? h('p', { class: 'muted' }, text) : null, field,
        h('div', { class: 'modal-actions' },
          h('button', { class: 'btn quiet', id: 'modal-cancel', onclick: () => done(input ? null : false) }, tr('row.cancel')),
          h('button', { class: 'btn ' + (danger ? 'danger' : 'primary'), id: 'modal-ok', onclick: () => done(input ? field.value.trim() : true) }, ok)))));
    setTimeout(() => (field || $('#modal-ok')).focus(), 0);
  });
}

// ---- installations (B006, B011) -------------------------------------------------------------
// Compatibility hosts and game folders. Detection reads metadata only; SixM does not change the
// original host or game. Removing an installation removes SixM's entry, never files.
const inspectedProfiles = new Set();
let onboarding = false;
async function firstRun() {
  if (!S.runtimePackage || SELFTEST || params.has('page') || params.has('scenario') || onboarding) return;
  onboarding = true;
  try {
    S.install = await msix.request('launcher.install', { action: 'state' });
    await folderAnswer();
    const state = S.install;
    if (!state.account_setup || state.profiles.some((p) => p.prepared)) return;
    if (S.account.state !== 'signed_in' || !S.account.verified || S.account.needs_public_username) {
      if (['home','account'].includes(S.page)) go('account');
      return;
    }
    if (!['home','account','installations'].includes(S.page)) return;
    if (S.page !== 'installations') go('installations');
    await loadInstall();
    await folderAnswer();
    const p = activeInstall();
    if (!p || p.prepared || S.install.setting_up || !p.host_dir || !p.game_dir || S.page !== 'installations') return;
    const results = S.installCandidates;
    if (results?.id !== p.id || results.best?.path !== p.host_dir ||
        results.best.host !== (p.host_choice || p.host)) return;
    if (!canPrepare(p) || p.id === S.install.setup_id) return;
    // With the release ZIP found, or without it: setup then checks the installed folder against the pinned release files.
    await installAct({ action:'prepare', id:p.id, archive: p.rdna ? '' : S.setupArchives.get(p.id) || '' });
  } finally { onboarding = false; }
}
let loadingInstall;
function canPrepare(p) {
  return !p.prepared && !!p.host_dir && !!p.game_dir && p.host_report?.state === 'found' &&
    p.game_report?.state === 'found' && !!p.game_report.executable_present &&
    ['larp', 'vodka', 'larp-amd'].includes(p.host) && p.multiplayer?.state !== 'unsupported_version';
}
let scanNumber = 0;
const familyName = (host) => ({larp:'LarpCity', vodka:'VODKA', 'vodka-rdna':'VODKA RDNA', 'larp-more-better':'Larp More Better'})[host] || host;
function compareVersions(a, b) {
  // Vodka Continued goes on from VODKA 0.9.2, whatever its own number.
  const line = v => /^continued-/.test(v) ? 1 : 0;
  if (line(a) !== line(b)) return line(a) - line(b);
  const parse = v => /^(?:rdna-|continued-)?(\d+)\.(\d+)(?:\.(\d+))?(?:-(?:rc|beta)\.(\d+))?$/.exec(v);
  const x = parse(a), y = parse(b);
  if (!x || !y) return 0;
  for (let i=1; i<=4; i++) {
    const fallback = i === 4 ? Number.MAX_SAFE_INTEGER : 0;
    const diff = Number(x[i] ?? fallback) - Number(y[i] ?? fallback);
    if (diff) return diff;
  }
  return 0;
}
function recommend(choices, hw) {
  const usable = choices.filter(c => c.reviewed && c.has_save !== false && (!hw?.known || c.host === 'larp' ||
    (c.host === 'vodka-rdna' ? hw.gpu_vendor === 'amd' : hw.gpu_vendor === 'nvidia' && hw.rtx !== false)));
  // Never compare version numbers across different ports. Two identical versions
  // may have separate saves, and a different LarpCity folder means a different save.
  if (!usable.length || usable.some(c => c.host !== usable[0].host)) return null;
  if (usable.length === 1) return usable[0];
  if (usable[0].host === 'larp') return null;
  usable.sort((a,b) => compareVersions(b.version,a.version));
  return compareVersions(usable[0].version,usable[1].version) > 0 ? usable[0] : null;
}
async function detectInstall(p, manual, newProfile = false) {
  const scan = ++scanNumber;
  const found = await msix.request('launcher.install', { action:'detect', host:p.host_choice || p.host,
    id:p.id, all_hosts:newProfile, deep:manual });
  const current = activeInstall();
  if (scan !== scanNumber || current?.id !== p.id || current.host !== p.host || current.rdna !== p.rdna ||
      current.host_dir !== p.host_dir || current.game_dir !== p.game_dir || current.prepared || S.install.setting_up) return;
  const hw = S.install.hardware?.known ? S.install.hardware : found.gpu ? {known:true,gpu_vendor:found.gpu} : null;
  const choices = found.choices || [];
  const games = found.games || [];
  const best = recommend(choices,hw);
  const selected = choices.find(c => c.path === p.host_dir);
  const pick = p.host_dir ? selected : best;
  const patch = {};
  if (!p.host_dir && pick) {
    patch.host_dir = pick.path;
    if (pick.host !== (p.host_choice || p.host)) patch.host = pick.host;
  }
  const game = pick?.game || (games.length === 1 ? games[0].path : '');
  if (!p.game_dir && game) patch.game_dir = game;
  if (pick?.host === 'larp' && found.archive && !S.setupArchives.has(p.id)) S.setupArchives.set(p.id,found.archive);
  S.installCandidates = {id:p.id, choices, games, best, limited:found.limited, manual, hardware:hw,
    initial:newProfile && !manual && !p.host_dir && !p.game_dir, archive:found.archive};
  if (Object.keys(patch).length) S.install = await msix.request('launcher.install', { action:'update', id:p.id, ...patch });
  if (manual) {
    const count = choices.length;
    toast(count ? tr.count('setup.matches', count) : tr('setup.browse.hint'));
  }
}
async function selectDetected(p, results, choice, gameOnly = false) {
  const cur = activeInstall();
  if (cur !== p || cur.prepared || S.install.setting_up || results !== S.installCandidates ||
      results.id !== p.id || results.saving || !(gameOnly ? results.games : results.choices).includes(choice)) return;
  const patch = gameOnly ? {game_dir:choice.path} : {host_dir:choice.path};
  if (!gameOnly) {
    if (choice.host !== (cur.host_choice || cur.host)) patch.host = choice.host;
    if (!cur.game_dir && choice.game) patch.game_dir = choice.game;
    if (choice.host !== 'larp') S.setupArchives.delete(cur.id);
    else if (results.archive && !S.setupArchives.has(cur.id)) S.setupArchives.set(cur.id,results.archive);
  }
  results.saving = true;
  try {
    await installAct({action:'update',id:p.id,...patch});
    if (results.initial && !SELFTEST) await folderAnswer();
    const updated = activeInstall();
    if (!results.initial || SELFTEST || !S.runtimePackage || S.page !== 'installations' ||
        S.account.state !== 'signed_in' || !S.account.verified || S.account.needs_public_username ||
        S.installCandidates !== results || S.install.setting_up || updated?.id !== p.id ||
        updated.id === S.install.setup_id || !canPrepare(updated) ||
        updated.host_dir !== (patch.host_dir || p.host_dir) || updated.game_dir !== (patch.game_dir || p.game_dir)) return;
    const match = results.choices.find(c=>c.path === updated.host_dir && c.host === (updated.host_choice || updated.host));
    if (!match || !recommend([match], S.install.hardware?.known ? S.install.hardware : results.hardware)) return;
    results.initial = false;
    await installAct({action:'prepare',id:p.id,archive:updated.rdna ? '' : S.setupArchives.get(p.id) || ''});
  } finally { results.saving = false; }
}
function newerVodka(current, source, rdna) {
  const continued = /^continued-/;
  if (!rdna && continued.test(current) !== continued.test(source)) return continued.test(source);
  const match = rdna ? /^rdna-(\d+)\.(\d+)\.(\d+)$/ : /^(?:continued-)?(\d+)\.(\d+)\.(\d+)$/;
  const from = match.exec(current), to = match.exec(source);
  if (!from || !to) return false;
  for (let i=1; i<=3; i++) if (+to[i] !== +from[i]) return +to[i] > +from[i];
  return false;
}
// The active installation when it is still the one `p` was: the list is made anew with every answer from the launcher.
const sameInstall = (p) => { const cur = activeInstall(); return cur && cur.id === p.id && cur.host_dir === p.host_dir && cur.rdna === p.rdna ? cur : null; };
async function checkHostSource(p) {
  const found = await msix.request('launcher.install', { action: 'check_source', id: p.id });
  const cur = sameInstall(p); // a folder answer can have refreshed the list meanwhile
  if (!cur || S.install.setting_up) return;
  cur.sourceVersion = found.version || '';
  cur.sourceNewer = found.reviewed && newerVodka(cur.version, found.version, cur.rdna);
}
async function fillInstall() {
  S.install = await msix.request('launcher.install', { action: 'state' });
  if (checking(activeInstall()) && ['installations', 'home'].includes(S.page)) render(); // "Checking…" at once
  // Settings reads the active profile. Only the setup page should create one or scan for games.
  if (!S.install.account_setup || S.page !== 'installations') return;
  const newProfile = !S.install.profiles.length;
  if (newProfile) S.install = await msix.request('launcher.install', { action: 'create', host: 'larp' });
  const p = activeInstall();
  if (S.page === 'installations' && p?.prepared_root && p.host === 'vodka' && !S.install.setting_up) {
    await checkHostSource(p);
  }
  if (p && ['larp', 'vodka'].includes(p.host) && !p.prepared && !S.install.setting_up && !inspectedProfiles.has(p.id)) {
    // A previous launch may have closed partway through the initial scan.
    const empty = S.install.profiles.length === 1 && p.host === 'larp' && !p.host_dir;
    await detectInstall(p, false, newProfile || empty);
    inspectedProfiles.add(p.id);
  }
}
async function loadInstall() {
  if (!loadingInstall) loadingInstall = fillInstall().finally(() => { loadingInstall = null; });
  try { await loadingInstall; } catch (e) { toast(e.message, 'bad'); }
  if (['installations', 'home', 'settings'].includes(S.page)) render();
}
async function installAct(args, okText) {
  try {
    S.install = await act('launcher.install', args, okText);
    if (args.action === 'activate' || args.action === 'create' || args.action === 'duplicate') {
      S.installCandidates = null;
      S.instSel = S.install.active;
      await loadInstall();
    }
  } catch { /* toast shown */ }
  render();
}
async function assignPreset(id, preset) {
  try {
    S.gfx = await act('launcher.graphics', { action: 'assign', install: id, preset }, tr('play.preset.set', { name: presetLabel(preset) }));
    S.install = await msix.request('launcher.install', { action: 'state' });
  } catch { /* shown */ }
  render();
}
async function validateInstall(id) {
  try {
    const r = await act('launcher.install', { action: 'validate', id });
    S.install = r.state;
    S.validation.set(id, r.validation);
    const failed = r.validation.filter((c) => !c.ok).length;
    toast(failed ? tr.count('setup.checks', failed) : tr('setup.validated'), failed ? '' : 'good');
  } catch { /* shown */ }
  render();
}
async function removeInstall(p) {
  const yes = await modal({ title: tr('setup.remove.title', { name: p.name }), ok: tr('setup.remove'), danger: true,
    text: tr('setup.remove.text') +
      (p.prepared_root ? tr('setup.remove.copy') : '') });
  if (yes) await installAct({ action: 'delete', id: p.id }, tr('setup.removed'));
}
// `hint` (folder_hint.hpp): the chosen folder is beside the right one; `use` takes the folder it names.
function detectLine(report, kind, hint, use) {
  if (!report || report.state === 'not_set') return h('div', { class: 'detect dim' }, tr('setup.found.none'));
  if (report.state === 'checking') return h('div', { class: 'detect dim', id: 'install-' + kind + '-checking', role: 'status' }, tr('setup.found.checking'));
  if (hint) return h('div', { class: 'detect bad', id: 'install-' + kind + '-hint' }, h('i', { class: 'dot bad' }), h('span', {}, tr.said(hint.text) + ' ',
    hint.path ? h('button', { class: 'link-btn', id: 'install-' + kind + '-use', title: hint.path, onclick: () => use(hint.path) }, tr('setup.found.use', { path: hint.path })) : null));
  if (report.state !== 'found') return h('div', { class: 'detect bad' }, h('i', { class: 'dot bad' }), tr.said(report.message));
  const bits = kind === 'host'
    ? [report.program ? report.program.split('\\').pop() : report.marker, report.version ? tr('setup.found.version', { version: report.version, source: tr.said(report.version_source) }) : tr('setup.found.unknown')]
    : [report.title || report.identity, report.version ? tr('setup.found.version', { version: report.version, source: tr.said(report.version_source) }) : tr('setup.found.unknown'),
       report.executable ? (tr(report.executable_present ? 'setup.found.present' : 'setup.found.missing', { file: report.executable })) : null];
  return h('div', { class: 'detect' }, h('i', { class: 'dot good' }), bits.filter(Boolean).join(' · '));
}
// Which GTA VI port the host folder holds (the launcher's host catalogue): a one-click switch when the profile
// names another host, or the reason this port cannot join SixM servers.
function portLine(p) {
  const port = p.port;
  if (!port) return null;
  // A fork prepared through another host's profile is chosen by its own name.
  const choice = port.choice || port.host || port.id;
  const host = port.host || port.id;
  const label = port.label + (port.version ? ' ' + port.version : '');
  // A port SixM cannot run: one plain sentence, a link to what to install instead, and the details on hover.
  const instead = port.instead ? h('button', { class: 'link-btn', id: 'install-port-instead', title: port.instead.url,
    onclick: () => quiet(act('launcher.install', { action: 'open_release', release: port.instead.label }, tr('setup.port.opened', { host: port.instead.label }))) }, tr('setup.port.get', { host: port.instead.label })) : null;
  const why = tr.said(port.message || port.reason);
  // Another port SixM cannot use as it is: the line above says why.
  if (p.other_port && !port.host) return instead && h('div', { class: 'detect', id: 'install-port', title: port.reason }, instead);
  if (host === p.host) {
    return port.host ? null : h('div', { class: 'detect bad', id: 'install-port', title: port.reason }, h('i', { class: 'dot bad' }), tr('setup.port.wrong', { port: label, why }), instead);
  }
  const use = port.selectable ? h('button', { class: 'link-btn', id: 'install-port-use', onclick: () => quiet(installAct({ action: 'update', id: p.id, host: choice, host_dir: port.root }, tr('setup.port.set', { host: port.label }))) }, tr('setup.port.use', { host: port.label })) : null;
  return h('div', { class: 'detect', id: 'install-port', title: port.host ? '' : port.reason }, h('i', { class: 'dot ' + (port.host ? 'good' : 'bad') }),
    tr('setup.port.holds', { port: label }), port.host ? '' : why + ' ', port.host ? use : (instead || use));
}
function gpuFit(p) {
  const hw = S.install.hardware;
  if (!hw || !hw.known) return tr('setup.gpu.unknown');
  const card = (id) => tr('setup.gpu.' + id, { gpu: hw.gpu });
  // VODKA is for NVIDIA RTX, VODKA RDNA for AMD Radeon: on the wrong card, one click switches this installation.
  const use = (choice, label) => h('button', { class: 'link-btn', id: 'install-gpu-switch', onclick: () => quiet(installAct({ action: 'update', id: p.id, host: choice }, tr('setup.port.set', { host: label }))) }, tr('setup.port.use', { host: label }));
  if (p.other_port) return hw.gpu;
  if (p.host === 'vodka' && p.rdna) {
    if (hw.gpu_vendor === 'amd') return card('rdna_ok');
    return [card('rdna_wrong'), hw.gpu_vendor === 'nvidia' ? use('vodka', 'VODKA') : null];
  }
  if (p.host === 'vodka') {
    if (hw.gpu_vendor === 'nvidia') return card(hw.rtx ? 'rtx_ok' : 'rtx_wrong');
    if (hw.gpu_vendor === 'amd') return [card('amd'), use('vodka-rdna', 'VODKA RDNA')];
    return card('other');
  }
  if (p.host === 'larp') return hw.gpu_vendor === 'nvidia' ? hw.gpu : card('larp');
  return hw.gpu;
}
function renderInstallations() {
  const page = $('#page-installations');
  page.lang = tr.language;
  page.setAttribute('aria-label', tr('setup.title'));
  const st = S.install;
  if (!S.instSel || !st.profiles.some((x) => x.id === S.instSel)) S.instSel = st.active;
  const p = st.profiles.find((x) => x.id === S.instSel);
  const add = h('button', { class: 'btn', id: 'install-add', onclick: () => quiet(installAct({ action: 'create', host: st.account_setup ? 'larp' : (p ? p.host : 'larp') })), html: ICON.plus + '<span>' + tr('setup.add') + '</span>' });
  const list = h('div', { class: 'inst-list', role: 'listbox', 'aria-label': tr('setup.title') }, st.profiles.map((x) =>
    h('button', { class: 'inst-item' + (x.id === S.instSel ? ' selected' : ''), role: 'option', 'aria-selected': x.id === S.instSel ? 'true' : 'false', 'data-id': x.id,
      onclick: () => { S.instSel = x.id; S.installCandidates = null; renderInstallations(); } },
      h('span', { class: 'ii-main' }, h('b', {}, x.name), h('small', {}, hostLine(x))),
      x.id === st.active ? h('span', { class: 'tag mine', title: tr('setup.active.about') }, tr('setup.active')) : null,
      mpBadge(x.multiplayer))));
  fill(page,
    h('div', { class: 'page-head' }, h('h1', {}, tr('setup.title')), h('span', { class: 'count' }, tr.count('setup.count', st.profiles.length)), h('span', { class: 'spacer' }), add),
    st.profiles.length ? h('div', { class: 'split' }, list, p ? installDetail(p) : null)
      : h('div', { class: 'list-empty', style: 'border-top:1px solid var(--line)' }, h('b', {}, tr('setup.empty')),
          tr('setup.empty.text'),
          h('div', {}, h('button', { class: 'btn primary', onclick: () => quiet(installAct({ action: 'create', host: 'larp' })) }, tr('setup.add')))));
}
function installDetail(p) {
  const st = S.install;
  const update = (patch, okText) => installAct({ action: 'update', id: p.id, ...patch }, okText);
  const name = h('input', { type: 'text', id: 'install-name', value: p.name, maxlength: 40, 'aria-label': tr('setup.name'), class: 'title-input' });
  name.addEventListener('change', () => { if (name.value.trim()) update({ name: name.value.trim() }, tr('setup.renamed')); });
  const host = h('select', { id: 'install-host', 'aria-label': tr('setup.host') }, st.hosts.map((x) => h('option', { value: x.id }, x.choice || x.label)));
  host.value = p.host_choice || p.host;
  host.addEventListener('change', async () => {
    S.installCandidates = null;
    S.setupArchives.delete(p.id);
    const selected = host.value;
    await update({ host: selected, ...(p.prepared ? {} : { host_dir: '' }) });
    const cur = activeInstall();
    if (cur?.id === p.id && !cur.prepared && (cur.host_choice || cur.host) === selected && ['larp', 'vodka'].includes(cur.host)) {
      await detectInstall(cur, false).catch((e) => toast(e.message, 'bad'));
      renderInstallations();
    }
  });
  const preset = h('select', { id: 'install-preset', 'aria-label': tr('setup.preset') }, presets().map((x) => h('option', { value: x.id }, x.name)));
  preset.value = p.graphics_preset;
  preset.addEventListener('change', () => quiet(assignPreset(p.id, preset.value)));
  const folder = (key, purpose, placeholder) => {
    const i = h('input', { type: 'text', id: 'install-' + purpose, value: p[key], placeholder, spellcheck: 'false' });
    i.addEventListener('change', () => update({ [key]: i.value.trim() }));
    return i;
  };
  const browse = (key, purpose) => h('button', { class: 'btn', onclick: async () => {
    const r = await act('launcher.pick_folder', { purpose });
    if (r.path) update({ [key]: r.path });
  } }, tr('setup.browse'));
  const detect = h('button', { class:'btn quiet', id:'install-detect', disabled:p.host === 'custom' || p.prepared || st.setting_up,
    onclick: async () => {
      detect.disabled = true;
      detect.textContent = tr('setup.searching');
      try {
        if (p.id !== st.active) await installAct({action:'activate', id:p.id});
        const cur = activeInstall();
        if (cur?.id !== p.id || cur.prepared || S.install.setting_up) return;
        if (['larp','vodka'].includes(cur.host)) await detectInstall(cur,true,!cur.host_dir && cur.host==='larp');
        else {
          const r = await act('launcher.install',{action:'detect',host:cur.host_choice || cur.host,id:cur.id});
          if (activeInstall()?.id !== cur.id) return;
          const choices = r.candidates.map(path => ({host:cur.host,path}));
          S.installCandidates = {id:cur.id,choices,games:[],manual:true};
          if (!cur.host_dir && choices.length === 1) await update({host_dir:choices[0].path});
          if (!choices.length) toast(tr('setup.browse.hint'));
        }
      } catch (e) { toast(e.message,'bad'); } finally { render(); }
    } }, tr('setup.detect'));
  const results = p.id === st.active && !p.prepared && S.installCandidates?.id === p.id ? S.installCandidates : null;
  const candidates = results && (results.choices.length > 1 || results.choices.some(c=>c.path !== p.host_dir))
    ? h('div', {class:'candidates install-matches'}, h('b',{}, tr(p.host_dir ? 'setup.choices.more' : 'setup.choices')),
      results.choices.map(c => h('button',{class:'link-btn',disabled:st.setting_up || p.host_dir===c.path,onclick:()=>selectDetected(p,results,c)},
        (c.label || familyName(c.host)) + ' ' + (c.version?.replace(/^rdna-/,'') || tr('setup.choice.unknown')) +
        (c.path===p.host_dir?tr('setup.choice.selected'):c===results.best?tr('setup.choice.best'):c.reviewed===false?tr('setup.choice.unreviewed'):''),
        c.has_save===false ? tr('setup.choice.no_save') : '',
        h('small',{},c.path)))) : null;
  const gameChoices = results && results.games.length > 0 && (results.games.length > 1 || results.games[0].path !== p.game_dir)
    ? h('div',{class:'candidates install-matches'},h('b',{},tr('setup.games')),
      results.games.map(c=>h('button',{class:'link-btn',disabled:st.setting_up || p.game_dir===c.path,
        onclick:()=>selectDetected(p,results,c,true)},tr('setup.game', { version: c.version }) + (p.game_dir===c.path?tr('setup.choice.selected'):''),h('small',{},c.path)))) : null;
  const fact = (k, v, id) => [h('dt', {}, k), h('dd', { id }, v)];
  const setup = st.account_setup && !p.prepared && ['larp', 'larp-amd', 'vodka'].includes(p.host);
  const rt = st.runtime || {};
  const validation = S.validation.get(p.id);
  const folderBtn = (which, label) => h('button', { class: 'btn small quiet', onclick: () => quiet(act('launcher.installation_folder', { id: p.id, which })) }, label);
  return h('div', { class: 'inst-detail' },
    h('div', { class: 'inst-head' }, name, mpBadge(p.multiplayer, 'install-mp'),
      h('span', { class: 'spacer' }),
      h('div', { class: 'inst-actions' }, p.id === st.active ? h('span', { class: 'dim small-text' }, tr('setup.active.about')) : h('button', { class: 'btn small', id: 'install-activate', onclick: () => quiet(installAct({ action: 'activate', id: p.id }, tr('setup.uses', { name: p.name }))) }, tr('setup.use')),
      h('button', { class: 'btn small quiet', id: 'install-validate', onclick: () => quiet(validateInstall(p.id)) }, tr('setup.validate')),
      h('button', { class: 'btn small quiet', id: 'install-duplicate', onclick: () => quiet(installAct({ action: 'duplicate', id: p.id }, tr('setup.duplicated'))) }, tr('setup.duplicate')),
      h('button', { class: 'btn small quiet', id: 'install-delete', onclick: () => quiet(removeInstall(p)) }, tr('setup.remove')))),
    h('p', { class: 'mp-reason' }, tr.said(p.multiplayer.reason)),
    rdnaGuide(p),
    h('dl', { class: 'facts inst-facts' },
      fact(setup ? tr('setup.step1') : tr('setup.host'), host),
      fact(tr(p.prepared ? 'setup.copy' : 'setup.version'), p.version ? hostVersion(p.version) : tr('setup.version.unknown'), 'install-version'),
      p.prepared_root && p.host === 'vodka' && p.id === st.active && fact(tr('setup.original'),
        h('div', { class: 'path-row' },
          p.sourceVersion ? hostVersion(p.sourceVersion) : p.sourceVersion === '' ? tr('setup.original.unknown') : '',
          h('button', { class:'btn small quiet', disabled:st.setting_up, onclick:()=>quiet(checkHostSource(p).then(renderInstallations)) }, tr('setup.original.check')),
          p.sourceNewer && h('button', { class:'btn small primary', id:'sync-vodka', disabled:st.setting_up, onclick:()=>quiet((async()=>{
            const expected = p.sourceVersion;
            await checkHostSource(p);
            const cur = sameInstall(p);
            if (!cur || S.install.setting_up || !cur.sourceNewer || cur.sourceVersion !== expected) return renderInstallations();
            await installAct({action:'prepare',id:p.id,archive:''});
          })()) }, tr('setup.original.update', { version: hostVersion(p.sourceVersion) }))), 'source-version'),
      !setup && fact(tr('setup.preset'), preset),
      !setup && fact(tr('setup.runtime'), [rt.launcher, rt.native ? 'native ' + rt.native : '', rt.protocol ? 'protocol ' + rt.protocol : ''].filter(Boolean).join(' · ') || '—'),
      fact(tr('setup.card'), gpuFit(p)),
      !setup && fact(tr('setup.last'), p.last_launch ? fmtDate(p.last_launch) : tr('setup.last.never'), 'install-last-launch')),
    validation ? h('ul', { class: 'checks', id: 'install-checks' }, validation.map((c) =>
      h('li', { class: c.ok ? 'ok' : 'bad' }, h('i', { class: 'dot ' + (c.ok ? 'good' : 'bad') }), h('b', {}, tr.said(c.name)), h('span', {}, tr.said(c.detail))))) : null,
    p.host === 'custom' ? settingRow(tr('setup.custom'), tr('setup.custom.about'), (() => {
      const c = h('input', { type: 'text', id: 'install-custom-name', value: p.custom_name, maxlength: 40, placeholder: tr('setup.custom.mine') });
      c.addEventListener('change', () => update({ custom_name: c.value.trim() }));
      return c;
    })()) : null,
    h('section', { class: 'group compact' }, h('h2', {}, tr(setup ? 'setup.step2' : 'setup.locations')),
      h('p', { class: 'dim small-text' }, tr.nodes('setup.untouched', { storage:
        h('button', { class: 'link-btn', id: 'install-storage', onclick: () => quiet(openStorage()) }, tr('setup.storage')) })),
      h('div', { class: 'setting stack' },
        h('div', { class: 's-text' }, h('b', {}, tr(p.prepared ? 'setup.folder.prepared' : 'setup.folder')),
          h('small', {}, p.prepared ? tr('setup.folder.prepared.about') : p.other_port ? tr('setup.folder.port') : p.host === 'vodka' ? tr('setup.folder.vodka') : p.host === 'larp' ? tr('setup.folder.larp') : tr('setup.folder.other', { host: p.host_label }))),
        h('div', { class: 'path-row' }, folder('host_dir', 'host', 'C:\\…\\' + p.host_label), browse('host_dir', 'host'), detect),
        candidates, results?.limited && h('small',{}, tr(results.manual ? 'setup.limit' : 'setup.limit.first')), detectLine(p.host_report, 'host', p.host_hint, (path) => update({ host_dir: path })), portLine(p)),
      h('div', { class: 'setting stack' },
        h('div', { class: 's-text' }, h('b', {}, tr('setup.game_folder')), h('small', {}, tr('setup.game_folder.about'))),
        h('div', { class: 'path-row' }, folder('game_dir', 'game', 'C:\\…\\Game'), browse('game_dir', 'game')),
        gameChoices, detectLine(p.game_report, 'game', p.game_hint, (path) => update({ game_dir: path }))),
      !setup && h('div', { class: 'folder-row' }, folderBtn('host', tr('setup.open.host')), p.prepared_root ? folderBtn('prepared', tr('setup.open.prepared')) : null,
        p.prepared_root ? folderBtn('logs', tr('setup.open.logs')) : null, folderBtn('backups', tr('setup.open.backups')))),
    startingSave(p),
    setupWizard(p),
    setup && h('details', {}, h('summary', {}, tr('setup.more')),
      h('dl', { class: 'facts inst-facts' }, fact(tr('setup.preset'), preset),
        fact(tr('setup.last'), p.last_launch ? fmtDate(p.last_launch) : tr('setup.last.never'), 'install-last-launch')),
      folderBtn('host', tr('setup.open.host')), folderBtn('backups', tr('setup.open.backups'))));
}
// Starting save: a community save at the start of a chapter, put into SixM's prepared copy (the player's own save is
// backed up first; Restore puts it back). Shown once the installation is prepared.
function startingSave(p) {
  if (!p.prepared) return null;
  const st = S.saveState && S.saveState.install === p.id ? S.saveState : null;
  if (!st) { quiet(msix.request('launcher.starting_save', { action: 'state', id: p.id }).then((v) => { S.saveState = v; if (S.page === 'installations') renderInstallations(); })); return null; }
  const pick = h('select', { id: 'starting-save', 'aria-label': tr('setup.save.start'), disabled: st.busy || S.saveBusy },
    h('option', { value: '' }, tr('setup.save.keep')), st.saves.map((x) => h('option', { value: x.id }, tr.said(x.label) + ' \u00b7 ' + tr.said(x.detail))));
  pick.value = st.current || '';
  pick.addEventListener('change', async () => {
    const save = st.saves.find((x) => x.id === pick.value);
    if (!save) { pick.value = st.current || ''; if (st.backups) toast(tr('setup.save.go_back'), ''); return; }
    if (!await modal({ title: tr('setup.save.title', { save: tr.said(save.label) }), text: tr('setup.save.text', { size: fmtBytes(save.size) }), ok: tr('setup.save.use', { save: tr.said(save.label) }) })) { pick.value = st.current || ''; return; }
    S.saveBusy = true; renderInstallations();
    try { S.saveState = await msix.request('launcher.starting_save', { action: 'apply', id: p.id, save: save.id }); toast(tr('setup.save.done', { save: tr.said(save.label) }), 'good'); }
    catch (e) { toast(e.message || String(e), 'bad'); }
    S.saveBusy = false; renderInstallations();
  });
  const restore = async () => {
    if (!await modal({ title: tr('setup.save.restore.title'), text: tr('setup.save.restore.text', { when: backupWhen(st.latest_backup) }), ok: tr('setup.save.restore.ok') })) return;
    try { S.saveState = await msix.request('launcher.starting_save', { action: 'restore', id: p.id }); toast(tr('setup.save.restored'), 'good'); }
    catch (e) { toast(e.message || String(e), 'bad'); }
    renderInstallations();
  };
  return h('section', { class: 'group compact' }, h('h2', {}, tr('setup.save')),
    settingRow(tr('setup.save.start'), S.saveBusy ? tr('setup.save.working') : tr('setup.save.about'),
      pick, st.backups ? h('button', { class: 'btn quiet', id: 'restore-save', disabled: S.saveBusy, onclick: () => quiet(restore()) }, tr('setup.save.restore')) : null));
}
const backupWhen = (name) => /^\d{8}-\d{6}$/.test(name || '')
  ? new Date(Date.UTC(+name.slice(0, 4), +name.slice(4, 6) - 1, +name.slice(6, 8), +name.slice(9, 11), +name.slice(11, 13))).toLocaleString([], { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit' })
  : tr('setup.save.restore.last');
// VODKA RDNA (AMD Radeon): how to get it ready, in one short paragraph, until SixM has prepared it.
function rdnaGuide(p) {
  if (p.host === 'vodka' && p.rdna && p.rdna_folder_mismatch)
    return h('div', { class: 'note bad', id: 'install-rdna-mismatch' }, h('b', {}, tr('setup.rdna.wrong')),
      tr('setup.rdna.wrong.text'));
  if (p.host !== 'vodka' || !p.rdna || p.prepared) return null;
  const open = p.rdna_release ? h('button', { class: 'link-btn', id: 'install-rdna-release', title: p.rdna_release,
    onclick: () => quiet(act('launcher.install', { action: 'open_release', release: 'VODKA RDNA' }, tr('setup.rdna.opened'))) }, tr('setup.rdna.get')) : null;
  return h('div', { class: 'note', id: 'install-rdna-guide' }, h('b', {}, tr('setup.rdna')),
    tr('setup.rdna.text'), open);
}
// Prepare for multiplayer: what setup checks, in order, and where it stands.
function setupWizard(p) {
  const st = S.install;
  if (!st.account_setup || !['larp', 'vodka', 'larp-amd'].includes(p.host)) return null;
  const vodka = p.host === 'vodka', amd = p.host === 'larp-amd', rdna = vodka && p.rdna;
  const hostName = rdna ? 'VODKA RDNA' : vodka || amd ? p.host_label : 'LarpCity';
  const zipName = tr(vodka ? 'setup.zip.vodka' : amd ? 'setup.zip.amd' : 'setup.zip.larp');
  // Which releases SixM prepares is the launcher's release table (SixM host-profiles.json): the installation status says.
  const versionBad = p.multiplayer && p.multiplayer.state === 'unsupported_version';
  if (p.prepared) {
    const run = async (action) => {
      if (action === 'content_remove' && !(await modal({title: tr('setup.content.remove.title'), text: tr('setup.content.remove.text'), ok: tr('setup.remove'), danger: true}))) return;
      await installAct({ action, id: p.id });
    };
    const button = (action, title) => h('button', { class: 'btn', disabled: st.setting_up, onclick: () => quiet(run(action)) }, title);
    return h('section', { class: 'group compact' }, h('h2', {}, tr('setup.content')),
      h('p', {}, tr('setup.content.about')),
      h('div', { class: 'path-row' }, button('content_repair',tr('setup.content.repair')), button('content_rollback',tr('setup.content.back')), button('content_remove',tr('setup.content.remove'))),
      st.setup_id === p.id ? h('p', {role: 'status'}, st.setting_up ? tr('setup.content.working') : tr.said(st.setup_error || st.setup_result || '')) : null);
  }
  const working = st.setting_up && st.setup_id === p.id;
  const failed = st.setup_id === p.id && st.setup_error;
  const archive = h('input', { id: 'setup-archive', type: 'text', value: S.setupArchives.get(p.id) || '', placeholder: tr('setup.zip.optional', { zip: zipName }), 'aria-label': tr('setup.zip.label', { host: hostName }) });
  archive.addEventListener('input', () => { S.setupArchives.set(p.id, archive.value); });
  const pick = async () => {
    const result = await act('launcher.pick_folder', { purpose: 'archive' });
    if (result.path) { archive.value = result.path; S.setupArchives.set(p.id, result.path); renderInstallations(); }
  };
  const ready = canPrepare(p);
  const prepare = async () => {
    if (!ready || S.install.setting_up) return;
    const source = rdna ? '' : archive.value.trim();
    if (p.id !== S.install.active) await installAct({ action: 'activate', id: p.id });
    const cur = activeInstall();
    if (cur?.id !== p.id || cur.host !== p.host || cur.host_dir !== p.host_dir ||
        cur.game_dir !== p.game_dir || S.install.setting_up || !canPrepare(cur)) return;
    await installAct({ action: 'prepare', id: p.id, archive: source });
  };
  const hint = working ? tr('setup.now.working') :
    checking(p) ? tr('setup.now.checking') :
    [p.host_report, p.game_report].some((x) => x?.state === 'unreachable') ? tr('setup.now.unreachable') :
    versionBad ? tr.said(p.multiplayer.reason) :
    p.host_report?.state !== 'found' ? tr('setup.now.host', { host: hostName }) :
    !ready ? tr('setup.now.game') : tr('setup.now.ready');
  return h('section', { class: 'group compact wizard' },
    h('div', { class: 'path-row' },
      h('b', { role: 'status' }, hint),
      h('button', { id: 'prepare-host', class: 'btn primary', disabled: st.setting_up || !ready,
        onclick: () => quiet(prepare()) }, tr(working ? 'setup.preparing' : failed ? 'setup.retry' : 'setup.step3'))),
    failed ? h('div', { class: 'note bad', role: 'alert' }, tr.said(st.setup_error)) : null,
    rdna ? null : h('details', { open: !!archive.value || (!!failed && /zip|archive/i.test(st.setup_error)) },
      h('summary', { class: 'small-text' }, tr('setup.zip.use')),
      h('div', { class: 'path-row' }, archive,
        h('button', { class: 'btn', disabled: working, onclick: () => quiet(pick()) }, tr('setup.browse')))));
}

// ---- graphics (B011) ---------------------------------------------------------------------------
// One set of preferences, resolved per installation: installation > host > preset > host default.
const GFX_LABEL = { default: 'Host default', borderless: 'Borderless', windowed: 'Windowed', off: 'Off', on: 'On', boost: 'On + Boost',
  'series-s': 'Series S', 'series-x': 'Series X', dlss: 'DLSS', fsr: 'FSR', xess: 'XeSS', dittosr: 'DittoSR', mvfg: 'MVFG', ditto: 'Ditto',
  native: 'Native (DLAA)', ultra_quality: 'Ultra quality', quality: 'Quality', balanced: 'Balanced', performance: 'Performance', ultra_performance: 'Ultra performance',
  full: 'Full', down1: 'One level down', down2: 'Two levels down', match_monitor: 'Match monitor' };
const gfxLabel = (key, v) => GFX_LABEL[v] || (key === 'frame_rate' ? v + ' fps' : v);
const SOURCE_LABEL = { installation: 'This installation', host: 'Host override', preset: 'Preset', none: 'Host default' };
const STATE_NOTE = { applies: 'Before launch', staged: 'Prepared for VODKA', default: 'Not changed by SixM' };
async function loadGraphics(id) {
  try {
    const install = id || S.install.active; // none yet: the launcher's active installation
    // Hardware first (it takes milliseconds): the settings' hardware checks depend on it.
    if (!S.install.hardware) { await msix.request('launcher.hardware', {}); S.install = await msix.request('launcher.install', { action: 'state' }); }
    const g = await msix.request('launcher.graphics', install ? { action: 'state', install } : { action: 'state' });
    S.gfx = g;
    S.gfxError = '';
    resetDraft();
  } catch (e) { S.gfxError = e.message || String(e); }
  if (S.page === 'graphics') renderGraphics();
}
function scopeValues(scope) {
  const g = S.gfx;
  if (scope === 'install') return { ...g.overrides };
  if (scope === 'host') return { ...g.host_overrides };
  const p = g.store.presets.find((x) => x.id === g.install.preset);
  return { ...(p ? p.values : {}) };
}
function resetDraft(scope) {
  const g = S.gfx;
  if (!g || !g.install) { S.gfxDraft = null; return; }
  const sc = scope || (S.gfxDraft && S.gfxDraft.scope) || 'install';
  const preset = g.store.presets.find((x) => x.id === g.install.preset);
  S.gfxDraft = { scope: sc === 'preset' && preset && preset.builtin ? 'install' : sc, values: {} };
  S.gfxDraft.values = scopeValues(S.gfxDraft.scope);
}
const draftDirty = () => S.gfxDraft && JSON.stringify(sortObj(S.gfxDraft.values)) !== JSON.stringify(sortObj(scopeValues(S.gfxDraft.scope)));
const sortObj = (o) => Object.fromEntries(Object.entries(o).sort());
function gfxResolve(e) {
  const g = S.gfx, d = S.gfxDraft;
  const layer = { preset: e.preset_value, host: e.host_value, installation: e.install_value };
  if (d.scope === 'preset') layer.preset = d.values[e.key] || '';
  if (d.scope === 'host') layer.host = d.values[e.key] || '';
  if (d.scope === 'install') layer.installation = d.values[e.key] || '';
  for (const src of ['installation', 'host', 'preset']) if (layer[src]) return { value: layer[src], source: src };
  return { value: 'default', source: 'none' };
}
function gfxRow(k, e) {
  const g = S.gfx, d = S.gfxDraft;
  const r = gfxResolve(e);
  const own = d.values[k.key];
  const changed = (own || '') !== (scopeValues(d.scope)[k.key] || '');
  let state = e.state, reason = e.reason;
  if (changed || own !== undefined) { // preview the draft
    if (['no_adapter', 'unsupported'].includes(e.state)) { /* unchanged */ }
    else if (r.value === 'default') state = 'default';
    else if (!e.host_values.includes(r.value)) { state = 'value_unsupported'; reason = (g.adapter ? g.adapter.label : 'This host') + ' does not offer this value. Your preference is kept but not applied.'; }
    else if (e.state === 'hardware' && r.value === e.value) { /* keep the hardware reason */ }
    else state = g.adapter && g.adapter.staged ? 'staged' : 'applies';
  }
  const set = (v) => { if (v === 'default') delete d.values[k.key]; else d.values[k.key] = v; renderGraphics(); };
  const options = ['default', ...k.values];
  const offered = (v) => v === 'default' || e.host_values.includes(v);
  let control;
  const inherited = own === undefined;
  if (k.values.length === 2 && k.values[0] === 'off' && k.values[1] === 'on') {
    control = h('div', { class: 'seg', role: 'group', 'aria-label': k.label }, options.map((v) =>
      h('button', { 'aria-pressed': (inherited ? v === 'default' : own === v) ? 'true' : 'false', class: offered(v) ? '' : 'unoffered', title: offered(v) ? '' : 'Not offered by this host', onclick: () => set(v) },
        v === 'default' ? (inherited && r.value !== 'default' ? 'Inherit' : 'Default') : gfxLabel(k.key, v))));
  } else {
    control = h('select', { 'aria-label': k.label, 'data-key': k.key }, options.map((v) =>
      h('option', { value: v }, (v === 'default' ? (inherited && r.value !== 'default' ? 'Inherit: ' + gfxLabel(k.key, r.value) : 'Host default') : gfxLabel(k.key, v)) + (offered(v) ? '' : ' · not offered'))));
    control.value = inherited ? 'default' : own;
    control.addEventListener('change', () => set(control.value));
  }
  const note = state === 'applies' || state === 'staged'
    ? STATE_NOTE[state] + (e.when === 'restart' ? ' · read once at game start' : '')
    : state === 'default' ? STATE_NOTE.default : reason;
  const cls = ['unsupported', 'no_adapter'].includes(state) ? 'off' : ['value_unsupported', 'hardware'].includes(state) ? 'warn' : '';
  return h('div', { class: 'gfx-row ' + cls + (changed ? ' changed' : ''), 'data-key': k.key },
    h('div', { class: 'g-label' }, h('b', {}, k.label), h('small', {}, k.about)),
    h('div', { class: 'g-ctl' }, control),
    h('div', { class: 'g-meta' },
      h('span', { class: 'origin ' + r.source, title: 'Where the value comes from' }, r.value === 'default' ? 'Host default' : SOURCE_LABEL[r.source] + ': ' + gfxLabel(k.key, r.value)),
      h('small', { class: 'g-note', title: e.mechanism || '' }, note)),
    h('div', { class: 'g-reset' }, own !== undefined ? h('button', { class: 'icon-btn', title: 'Remove this override', 'aria-label': 'Remove ' + k.label + ' override', html: ICON.close, onclick: () => set('default') }) : null));
}
async function gfxCall(args, okText) {
  try {
    const r = await act('launcher.graphics', { install: S.gfx.install ? S.gfx.install.id : undefined, ...args }, okText);
    S.gfx = r;
    S.install = await msix.request('launcher.install', { action: 'state' });
    return r;
  } catch { return null; }
}
async function applyGraphics() {
  const d = S.gfxDraft, g = S.gfx;
  const args = { action: 'save', scope: d.scope, values: d.values, apply: true };
  if (d.scope === 'preset') args.preset = g.install.preset;
  const r = await gfxCall(args);
  if (!r) return;
  resetDraft();
  const res = r.result || {};
  if (res.applied) {
    const rep = res.report;
    toast(rep.written.length + rep.restored.length ? 'Applied: ' + (rep.written.length + rep.restored.length) + ' setting' + (rep.written.length + rep.restored.length === 1 ? '' : 's') + ' written.' + (rep.skipped.length ? ' ' + rep.skipped.length + ' skipped.' : '') : 'Saved. The host already had these values.', 'good');
  } else toast('Saved. ' + (res.error || g.writable_reason || 'It will be applied before the next Join.'));
  renderGraphics();
}
async function saveAsPreset() {
  const name = await modal({ title: 'Save as new preset', text: 'The effective settings of this installation become a preset you can assign to other installations.', input: { value: '' }, ok: 'Save preset' });
  if (!name) return;
  const values = {};
  for (const e of S.gfx.effective) { const r = gfxResolve(e); if (r.value !== 'default') values[e.key] = r.value; }
  const r = await gfxCall({ action: 'preset_create', name, values, apply: true }, 'Preset saved');
  if (!r) return;
  // The installation now uses the new preset; its own overrides are folded into it.
  if (Object.keys(S.gfx.overrides).length) await gfxCall({ action: 'save', scope: 'install', values: {} });
  resetDraft('install');
  renderGraphics();
}
async function presetMenu(p, what) {
  if (what === 'rename') {
    const name = await modal({ title: 'Rename preset', input: { value: p.name }, ok: 'Rename' });
    if (name) await gfxCall({ action: 'preset_rename', preset: p.id, name }, 'Preset renamed');
  } else if (what === 'delete') {
    if (await modal({ title: 'Delete ' + p.name + '?', text: 'Installations that use it go back to the default preset.', ok: 'Delete', danger: true }))
      await gfxCall({ action: 'preset_delete', preset: p.id }, 'Preset deleted');
  } else if (what === 'export') {
    const r = await gfxCall({ action: 'preset_export', preset: p.id });
    if (r && r.result && r.result.exported) toast('Preset exported: ' + r.result.exported, 'good');
  } else {
    await gfxCall({ action: 'preset_' + what, preset: p.id }, what === 'duplicate' ? 'Preset duplicated' : 'Default preset: ' + p.name);
  }
  resetDraft();
  renderGraphics();
}
async function importPreset() {
  try {
    const r = await msix.request('launcher.graphics_import', {});
    if (r.cancelled) return;
    S.gfx = r;
    toast('Preset imported', 'good');
  } catch (e) { toast(e.message, 'bad'); }
  renderGraphics();
}
function renderGraphics() {
  const page = $('#page-graphics');
  const g = S.gfx, st = S.install;
  if (!g) {
    fill(page, h('div', { class: 'page-head' }, h('h1', {}, 'Graphics')),
      S.gfxError ? h('div', { class: 'note bad', role: 'alert' }, 'Graphics settings could not be loaded: ' + S.gfxError + ' ',
        h('button', { class: 'btn small', onclick: () => quiet(loadGraphics()) }, 'Try again'))
        : h('div', { class: 'waiting', role: 'status' }, h('span', { class: 'spin' }), 'Reading your graphics preferences…'));
    return;
  }
  if (!g.install) {
    fill(page, h('div', { class: 'page-head' }, h('h1', {}, 'Graphics')),
      h('div', { class: 'list-empty', style: 'border-top:1px solid var(--line)' }, h('b', {}, 'No installation yet'), 'Add an installation first. Graphics preferences are applied to it.',
        h('div', {}, h('button', { class: 'btn primary', onclick: () => go('installations') }, 'Installations'))));
    return;
  }
  if (!S.gfxDraft) resetDraft();
  const d = S.gfxDraft, hw = g.hardware;
  const inst = h('select', { id: 'gfx-install', 'aria-label': 'Installation' }, st.profiles.map((x) => h('option', { value: x.id }, x.name)));
  inst.value = g.install.id;
  inst.addEventListener('change', () => quiet(loadGraphics(inst.value)));
  const builtins = g.store.presets.filter((p) => p.builtin), own = g.store.presets.filter((p) => !p.builtin);
  const current = g.store.presets.find((p) => p.id === g.install.preset);
  const customised = Object.keys(g.overrides).length > 0 || Object.keys(g.host_overrides).length > 0 || (current && !current.builtin);
  const quick = h('div', { class: 'seg presets', role: 'group', 'aria-label': 'Preset' },
    builtins.map((p) => h('button', { 'aria-pressed': g.install.preset === p.id && !customised ? 'true' : 'false', title: p.about, 'data-preset': p.id,
      onclick: async () => {
        if (draftDirty() && !(await modal({ title: 'Discard unsaved changes?', ok: 'Discard', danger: true }))) return;
        await gfxCall({ action: 'assign', preset: p.id }, 'Preset: ' + p.name);
        if (Object.keys(S.gfx.overrides).length && await modal({ title: 'Keep this installation\u2019s own settings?', text: 'This installation overrides ' + Object.keys(S.gfx.overrides).length + ' setting(s), which win over the preset.', ok: 'Remove them' }))
          await gfxCall({ action: 'save', scope: 'install', values: {} });
        resetDraft('install');
        renderGraphics();
      } }, p.name)),
    h('button', { 'aria-pressed': customised ? 'true' : 'false', title: own.length ? 'Your own presets or overrides' : 'Change any setting below', onclick: () => { resetDraft('install'); renderGraphics(); } }, 'Custom'));
  const ownSel = own.length ? (() => {
    const s = h('select', { 'aria-label': 'Your presets', id: 'gfx-own-preset' }, h('option', { value: '' }, 'Your presets…'), own.map((p) => h('option', { value: p.id }, p.name)));
    s.value = current && !current.builtin ? current.id : '';
    s.addEventListener('change', async () => { if (s.value) { await gfxCall({ action: 'assign', preset: s.value }, 'Preset: ' + presetLabel(s.value)); resetDraft(); renderGraphics(); } });
    return s;
  })() : null;
  const scopes = [['install', 'This installation'], ['host', 'All ' + g.install.host_label + ' installations']];
  if (current && !current.builtin) scopes.push(['preset', 'Preset ' + current.name]);
  const scope = h('div', { class: 'seg', role: 'group', 'aria-label': 'Edit' }, scopes.map(([v, l]) =>
    h('button', { 'aria-pressed': d.scope === v ? 'true' : 'false', 'data-scope': v, onclick: async () => {
      if (draftDirty() && !(await modal({ title: 'Discard unsaved changes?', ok: 'Discard', danger: true }))) return;
      resetDraft(v); renderGraphics();
    } }, l)));
  const effective = new Map(g.effective.map((e) => [e.key, e]));
  const groups = [['display', 'Display'], ['rendering', 'Rendering'], ['gameplay', 'View']];
  const dirty = draftDirty();
  const applied = g.applied && g.applied.at ? 'Applied ' + fmtDate(g.applied.at) : 'Not applied yet';
  const status = dirty ? 'Unsaved changes' : g.install.pending ? (g.writable ? 'Saved · not applied yet' : 'Saved · applies before the next Join') : applied;
  fill(page,
    h('div', { class: 'page-head' }, h('h1', {}, 'Graphics'), h('span', { class: 'spacer' }), inst),
    h('div', { class: 'gfx-head' },
      h('div', {}, h('small', {}, 'Host'), h('b', { id: 'gfx-host' }, g.install.host_label + (g.install.version ? ' ' + g.install.version : ''))),
      h('div', {}, h('small', {}, 'Graphics card'), h('b', { id: 'gfx-gpu' }, hw && hw.known ? hw.gpu + (hw.gpu_memory ? ' · ' + fmtGiB(hw.gpu_memory) : '') : 'Not detected')),
      h('div', {}, h('small', {}, 'Preset'), h('b', { id: 'gfx-preset' }, current ? current.name : 'Host defaults')),
      h('div', {}, h('small', {}, 'Configuration'), h('b', {}, g.adapter ? g.adapter.label : 'Unavailable'))),
    !g.adapter ? h('div', { class: 'note bad', id: 'gfx-no-adapter' }, g.adapter_reason, ' Your preferences are kept and can be assigned to another installation.') : null,
    g.adapter && g.adapter.staged ? h('div', { class: 'note' }, g.adapter.note) : null,
    g.store.read_only ? h('div', { class: 'note bad' }, g.store.load_error, ' ', h('button', { class: 'btn small', onclick: () => quiet(gfxCall({ action: 'reset_store' }, 'Preferences reset')) }, 'Move it aside and start again')) : null,
    gpuSection(g),
    h('div', { class: 'toolbar' }, quick, ownSel),
    h('div', { class: 'toolbar scope-row' }, h('span', { class: 'dim small-text' }, 'Changes apply to'), scope),
    groups.map(([id, label]) => h('section', { class: 'gfx-group' }, h('h2', {}, label),
      g.store.keys.filter((k) => k.group === id).map((k) => gfxRow(k, effective.get(k.key))))),
    presetSection(g),
    h('section', { class: 'gfx-group' }, h('h2', {}, 'Settings files'),
      settingRow('Restore original files', g.adapter ? 'Puts the host\u2019s settings files back as they were before SixM first changed them. Changes made in the game since then are lost.' : 'Nothing to restore.',
        h('button', { class: 'btn', id: 'gfx-rollback', disabled: !g.adapter || !g.applied, onclick: async () => {
          if (await modal({ title: 'Restore the original settings files?', text: 'SixM restores the files from its backup. Your preferences stay saved and are applied again on Apply or the next Join.', ok: 'Restore' }))
            { await gfxCall({ action: 'rollback' }, 'Original settings files restored'); resetDraft(); renderGraphics(); }
        } }, 'Restore'),
        h('button', { class: 'btn quiet', onclick: () => quiet(act('launcher.installation_folder', { id: g.install.id, which: 'backups' })) }, 'Backups'))),
    h('div', { class: 'gfx-bar' },
      h('span', { class: 'gfx-status' + (dirty ? ' dirty' : ''), id: 'gfx-status' }, status, !g.writable && g.adapter ? h('small', {}, g.writable_reason) : null),
      h('button', { class: 'btn quiet', id: 'gfx-revert', disabled: !dirty, onclick: () => { resetDraft(); renderGraphics(); } }, 'Revert'),
      h('button', { class: 'btn quiet', id: 'gfx-defaults', disabled: !Object.keys(d.values).length, onclick: async () => {
        if (await modal({ title: 'Restore defaults here?', text: 'Removes every value set for ' + scopes.find(([v]) => v === d.scope)[1].toLowerCase() + '. Apply to keep it.', ok: 'Clear' })) { d.values = {}; renderGraphics(); }
      } }, 'Restore defaults'),
      h('button', { class: 'btn', id: 'gfx-save-preset', onclick: () => quiet(saveAsPreset()) }, 'Save as new preset'),
      h('button', { class: 'btn primary', id: 'gfx-apply', disabled: !dirty && !(g.writable && (g.install.pending || !g.applied)), onclick: () => quiet(applyGraphics()) }, dirty ? 'Apply changes' : 'Apply now')));
}
// 0.2.41: which graphics card SixM's copy of the game runs on (Windows' per-program GPU preference for that copy).
function gpuSection(g) {
  const c = g.gpu;
  if (!c || (c.options.length < 2 && c.choice === 'auto')) return null;
  const label = (o) => o.name + (o.memory ? ' \u00b7 ' + fmtGiB(o.memory) : '') + (o.integrated ? ' (integrated)' : '') + (o.id === c.suggested ? ' \u00b7 suggested' : '');
  const sel = h('select', { id: 'gfx-gpu-choice', 'aria-label': 'Graphics card', disabled: !c.writable },
    h('option', { value: 'auto' }, 'Automatic (Windows decides)'),
    c.options.map((o) => h('option', { value: o.id }, label(o))));
  sel.value = c.missing ? 'auto' : c.choice;
  sel.addEventListener('change', async () => {
    await gfxCall({ action: 'gpu', gpu: sel.value }, 'Graphics card saved. It applies the next time the game starts.');
    renderGraphics();
  });
  const best = c.options.find((o) => o.id === c.suggested);
  const mismatch = c.used && c.expected && c.used.name !== c.expected;
  return h('section', { class: 'gfx-group', id: 'gfx-gpu-section' }, h('h2', {}, 'Graphics card'),
    settingRow('Graphics card', 'The card SixM\u2019s copy of the game runs on. Applies the next time the game starts.', sel),
    best && c.choice === 'auto' ? h('p', { class: 'dim small-text', id: 'gfx-gpu-suggest' }, 'This PC has more than one dedicated card. Suggested: ' + best.name + ' (most memory). Automatic stays until you choose.') : null,
    c.note && (c.choice !== 'auto' || c.missing) ? h('div', { class: 'note' + (c.exact ? '' : ' bad'), id: 'gfx-gpu-note' }, c.note) : null,
    !c.writable ? h('div', { class: 'note', id: 'gfx-gpu-busy' }, c.writable_reason) : null,
    h('p', { class: 'dim small-text', id: 'gfx-gpu-used' },
      c.used ? 'Last start used ' + c.used.name + (c.used.at ? ' (' + fmtDate(c.used.at) + ')' : '') + '.' : 'The card the game used shows here after its next start.',
      mismatch ? ' That is not the card expected here (' + c.expected + ').' : ''));
}
function presetSection(g) {
  const own = g.store.presets.filter((p) => !p.builtin);
  const row = (p) => h('div', { class: 'preset-row', 'data-preset': p.id },
    h('div', { class: 'p-main' }, h('b', {}, p.name, g.store.default_preset === p.id ? h('span', { class: 'tag mine' }, 'Default') : null),
      h('small', {}, p.builtin ? p.about : Object.keys(p.values).length + ' setting' + (Object.keys(p.values).length === 1 ? '' : 's'))),
    h('div', { class: 'p-actions' },
      g.store.default_preset !== p.id ? h('button', { class: 'btn small quiet', onclick: () => quiet(presetMenu(p, 'default')) }, 'Make default') : null,
      h('button', { class: 'btn small quiet', onclick: () => quiet(presetMenu(p, 'duplicate')) }, 'Duplicate'),
      p.builtin ? null : h('button', { class: 'btn small quiet', onclick: () => quiet(presetMenu(p, 'rename')) }, 'Rename'),
      h('button', { class: 'btn small quiet', onclick: () => quiet(presetMenu(p, 'export')) }, 'Export'),
      p.builtin ? null : h('button', { class: 'btn small quiet', onclick: () => quiet(presetMenu(p, 'delete')) }, 'Delete')));
  return h('section', { class: 'gfx-group' },
    h('div', { class: 'section-head' }, h('h2', {}, 'Presets'), h('button', { class: 'link', id: 'gfx-import', onclick: () => quiet(importPreset()) }, 'Import…')),
    h('p', { class: 'dim small-text', style: 'margin:0 0 6px' }, 'The default preset applies to installations without one of their own. Exported presets contain settings only: no paths, accounts or keys.'),
    h('div', { class: 'preset-list' }, g.store.presets.filter((p) => p.builtin).map(row), own.map(row)));
}

// ---- mods (C017) ------------------------------------------------------------------------------
// A library of packages the player already has. Importing copies a package into SixM's profile and
// inspects it; nothing is run. Presets name packages by hash. Servers advertise what they permit; the
// launcher shows it before Join, and the server makes the final decision.
const SEC_LABEL = { no_problem_found: 'No problem found', review_required: 'Review required', blocked: 'Blocked' };
const SEC_CLASS = { no_problem_found: 'supported', review_required: 'experimental', blocked: 'unsupported' };
const COMPAT_CLASS = { compatible: 'supported', experimental: 'experimental', imported: 'incomplete', review_required: 'experimental',
  multiplayer_not_established: 'incomplete', unsupported_host: 'unsupported', unsupported_build: 'unsupported', missing_dependency: 'unsupported',
  conflicting: 'unsupported', blocked: 'unsupported', quarantined: 'unsupported', missing: 'unsupported', changed: 'unsupported' };
const CATEGORIES = ['camera', 'visual', 'diagnostics', 'interface', 'gameplay', 'audio', 'world', 'developer', 'other'];
const modBadge = (c, id) => h('span', { class: 'compat ' + (COMPAT_CLASS[c.state] || 'incomplete'), title: (c.reasons || []).join(' '), id }, c.label);
const secBadge = (s) => h('span', { class: 'compat ' + SEC_CLASS[s] }, SEC_LABEL[s] || s);
const modPreset = (id) => (S.mods && S.mods.presets.find((p) => p.id === id)) || null;
const activeModPreset = () => S.mods && modPreset(S.mods.active_preset);
const policyLabel = (s) => (s.mods && s.mods.advertised ? s.mods.label : 'Standard');

async function loadMods(install) {
  try { S.mods = await msix.request('launcher.mods', { action: 'state', install: install || S.install.active || undefined }); S.modsError = ''; }
  catch (e) { S.modsError = e.message; }
  if (S.page === 'mods') renderMods();
  else if (S.page === 'home') renderHome();
}
async function modsCall(args, okText) {
  const r = await act('launcher.mods', { install: S.mods && S.mods.install ? S.mods.install : undefined, ...args }, okText);
  S.mods = r;
  render();
  return r;
}
async function importMod(kind) {
  const pick = await act('launcher.pick_folder', { purpose: kind === 'folder' ? 'mod_folder' : 'mod_file' });
  if (!pick.path) return;
  await importPath(pick.path);
}
async function importPath(path) {
  const r = await modsCall({ action: 'import', path });
  const res = r.result || {};
  S.modSel = res.lid;
  S.modTab = 'library';
  if (res.duplicate) toast('Already in your library', '');
  else toast(res.security === 'blocked' ? 'Imported and blocked: see why in its details. Nothing was run.' : 'Imported for inspection. Nothing was run.', res.security === 'blocked' ? 'bad' : 'good');
  renderMods();
}
async function scanModFolder() {
  const pick = await act('launcher.pick_folder', { purpose: 'mod_folder' });
  if (!pick.path) return;
  const r = await modsCall({ action: 'scan_folder', path: pick.path });
  S.modFound = { folder: pick.path, items: (r.result && r.result.found) || [] };
  renderMods();
}
async function modPresetMenu(p, what) {
  if (what === 'rename') {
    const name = await modal({ title: 'Rename mod preset', input: { value: p.name, max: 60 }, ok: 'Rename' });
    if (name) await modsCall({ action: 'preset_rename', preset: p.id, name }, 'Preset renamed');
  } else if (what === 'delete') {
    if (await modal({ title: 'Delete ' + p.name + '?', text: 'Installations that use it go back to the default mod preset. Packages stay in your library.', ok: 'Delete', danger: true }))
      await modsCall({ action: 'preset_delete', preset: p.id }, 'Preset deleted');
  } else if (what === 'export') {
    const r = await modsCall({ action: 'preset_export', preset: p.id });
    if (r.result && r.result.exported) toast('Preset exported: ' + r.result.exported, 'good');
  } else if (what === 'create') {
    const name = await modal({ title: 'New mod preset', input: { value: '', max: 60 }, ok: 'Create' });
    if (name) { const r = await modsCall({ action: 'preset_create', name }, 'Preset created'); S.modPresetSel = r.result.preset; }
  } else if (what === 'import') {
    const r = await modsCall({ action: 'preset_import' });
    if (r.result && r.result.preset) { S.modPresetSel = r.result.preset; toast('Preset imported. Packages it names that you do not have are shown as missing; SixM downloads nothing.', 'good'); }
  } else if (what === 'use') {
    await modsCall({ action: 'preset_assign', preset: p.id }, 'Mod preset: ' + p.name);
  } else {
    await modsCall({ action: 'preset_' + what, preset: p.id }, what === 'duplicate' ? 'Preset duplicated' : 'Default mod preset: ' + p.name);
  }
  renderMods();
}
async function approveMod(m) {
  if (m.security === 'review_required') {
    const ok = await modal({ title: 'Approve ' + m.name + ' anyway?',
      text: 'SixM’s checks found things it could not confirm (listed under Findings). Approving lets you select it in your presets. It does not make it safe, and SixM still decides per server what may run.', ok: 'Approve' });
    if (!ok) return;
    return modsCall({ action: 'approve', lid: m.lid, acknowledge: true }, 'Approved for your presets');
  }
  return modsCall({ action: 'approve', lid: m.lid }, 'Approved for your presets');
}

function modsFilter(list) {
  const q = (S.modSearch || '').trim().toLowerCase();
  return list.filter((m) => {
    if (S.modState === 'usable' && !['compatible', 'experimental'].includes(m.compat.state)) return false;
    if (S.modState === 'review' && m.security !== 'review_required' && m.compat.state !== 'review_required') return false;
    if (S.modState === 'blocked' && m.security !== 'blocked') return false;
    if (S.modCat && m.category !== S.modCat) return false;
    return !q || [m.name, m.id, m.author, m.category, m.version, m.original_name].some((x) => String(x || '').toLowerCase().includes(q));
  });
}
function renderMods() {
  const page = $('#page-mods');
  const st = S.install, m = S.mods;
  if (!m) {
    fill(page, h('div', { class: 'page-head' }, h('h1', {}, 'Mods')),
      S.modsError ? h('div', { class: 'note bad', role: 'alert' }, 'The mod library could not be loaded: ' + S.modsError + ' ', h('button', { class: 'btn small', onclick: () => quiet(loadMods()) }, 'Try again'))
        : h('div', { class: 'waiting', role: 'status' }, h('span', { class: 'spin' }), 'Reading your mod library…'));
    return;
  }
  const tab = S.modTab || 'library';
  const inst = st.profiles.length ? (() => {
    const s = h('select', { id: 'mods-install', 'aria-label': 'Installation' }, st.profiles.map((x) => h('option', { value: x.id }, x.name)));
    s.value = m.install || st.active;
    s.addEventListener('change', () => quiet(loadMods(s.value)));
    return s;
  })() : null;
  const preset = activeModPreset();
  const presetSel = h('select', { id: 'mods-preset', 'aria-label': 'Mod preset', disabled: !m.install }, m.presets.map((p) => h('option', { value: p.id }, p.name)));
  presetSel.value = m.active_preset;
  presetSel.addEventListener('change', () => quiet(modsCall({ action: 'preset_assign', preset: presetSel.value }, 'Mod preset: ' + modPreset(presetSel.value).name)));
  const host = m.install ? (st.profiles.find((x) => x.id === m.install) || {}) : null;
  const ready = preset ? preset.check.count - preset.check.problems : 0;
  fill(page,
    h('div', { class: 'page-head' }, h('h1', {}, 'Mods'), h('span', { class: 'count' }, m.records.length + (m.records.length === 1 ? ' package' : ' packages')),
      h('span', { class: 'spacer' }), inst,
      h('button', { class: 'btn quiet', id: 'mods-scan-folder', onclick: () => quiet(scanModFolder()) }, 'Find in folder…'),
      h('button', { class: 'btn', id: 'mods-import-folder', onclick: () => quiet(importMod('folder')) }, 'Import folder'),
      h('button', { class: 'btn primary', id: 'mods-import', onclick: () => quiet(importMod('file')), html: ICON.plus + '<span>Import</span>' })),
    h('div', { class: 'gfx-head mods-head' },
      h('div', {}, h('small', {}, 'Installation'), h('b', { id: 'mods-host' }, host ? (host.name || '') + (m.target.host ? ' · ' + m.target.host + (m.target.version ? ' ' + m.target.version : '') : '') : 'None')),
      h('div', {}, h('small', {}, 'Mod preset'), presetSel),
      h('div', {}, h('small', {}, 'Extensions'), h('b', { id: 'mods-ready' }, preset && preset.items.length ? ready + ' of ' + preset.items.length + ' usable' : 'None (clean)')),
      h('div', {}, h('small', {}, 'Loading in multiplayer'), h('b', { id: 'mods-loading', title: 'SixM does not load native extensions into multiplayer sessions until their coexistence with the SixM runtime has been established.' },
        m.native_staging ? 'Enabled (self-test)' : 'Not enabled yet'))),
    m.read_only ? h('div', { class: 'note bad' }, m.load_error, ' ', h('button', { class: 'btn small', onclick: () => quiet(modsCall({ action: 'reset_store' }, 'Library reset')) }, 'Move it aside and start again')) : null,
    S.modFound ? foundPanel() : null,
    h('div', { class: 'toolbar' },
      h('div', { class: 'seg', role: 'group', 'aria-label': 'View' }, [['library', 'Library'], ['presets', 'Presets'], ['about', 'How it works']].map(([v, l]) =>
        h('button', { 'aria-pressed': tab === v ? 'true' : 'false', 'data-tab': v, onclick: () => { S.modTab = v; renderMods(); } }, l))),
      tab === 'library' ? modsToolbar() : null),
    tab === 'library' ? modsLibrary() : tab === 'presets' ? modsPresets() : modsAbout());
}
function modsToolbar() {
  const search = h('input', { type: 'search', id: 'mods-search', placeholder: 'Search mods', value: S.modSearch || '', 'aria-label': 'Search mods' });
  search.addEventListener('input', () => { S.modSearch = search.value; const box = $('#mods-split'); if (box) box.replaceWith(modsLibrary()); });
  const cat = h('select', { id: 'mods-category', 'aria-label': 'Category' }, h('option', { value: '' }, 'All categories'), CATEGORIES.map((c) => h('option', { value: c }, c[0].toUpperCase() + c.slice(1))));
  cat.value = S.modCat || '';
  cat.addEventListener('change', () => { S.modCat = cat.value; renderMods(); });
  const chip = (v, l) => h('button', { class: 'chip-toggle', 'aria-pressed': (S.modState || '') === v ? 'true' : 'false', 'data-state': v, onclick: () => { S.modState = (S.modState || '') === v ? '' : v; renderMods(); } }, l);
  return [h('div', { class: 'search', html: ICON.search }, search), cat, chip('usable', 'Usable'), chip('review', 'Needs review'), chip('blocked', 'Blocked')];
}
function foundPanel() {
  const f = S.modFound;
  return h('section', { class: 'gfx-group', id: 'mods-found' },
    h('div', { class: 'section-head' }, h('h2', {}, 'Found in ' + f.folder.split(/[\\/]/).pop()),
      h('button', { class: 'link', onclick: () => { S.modFound = null; renderMods(); } }, 'Close')),
    f.items.length ? h('div', { class: 'preset-list' }, f.items.map((x) => h('div', { class: 'preset-row' },
      h('div', { class: 'p-main' }, h('b', {}, x.name), h('small', {}, x.kind + (x.size ? ' · ' + fmtBytes(x.size) : ''))),
      h('div', { class: 'p-actions' }, h('button', { class: 'btn small', onclick: () => quiet(importPath(x.path)) }, 'Import for inspection')))))
      : h('p', { class: 'dim small-text' }, 'No mod packages, archives or plugins at the top of this folder.'));
}
function modsLibrary() {
  const m = S.mods;
  const list = modsFilter(m.records).sort((a, b) => a.name.localeCompare(b.name));
  if (!list.some((x) => x.lid === S.modSel)) S.modSel = list.length ? list[0].lid : null;
  const sel = m.records.find((x) => x.lid === S.modSel);
  // Recommended mod menu: Kerosene (MIT, ACDevkit). SixM never ships it; installed in the player's own Larp folder,
  // a reviewed release loads in SixM Online too (Start-VisibleGame copies it into the SixM host by hash).
  const kerosene = h('section', { class: 'group compact', id: 'mods-kerosene' }, h('h2', {}, 'Recommended mod menu: Kerosene'),
    h('p', {}, 'Free mod menu for Larp. Put it in your Larp mods folder; SixM loads reviewed releases (0.11.0-alpha) online. Its vehicles only show for you; use F8 for shared ones.'),
    h('div', { class: 'path-row' }, h('code', {}, 'https://github.com/ACDevkit/Kerosene'),
      h('button', { class: 'btn', onclick: () => quiet(act('launcher.copy_text', { text: 'https://github.com/ACDevkit/Kerosene' }, 'Link copied: paste it into your browser')) }, 'Copy link')));
  if (!m.records.length)
    return h('div', { id: 'mods-split' }, kerosene, h('div', { class: 'list-empty', style: 'border-top:1px solid var(--line)' }, h('b', {}, 'No mods imported'),
      'Import a .sixmod, .zip, folder or plugin. SixM checks a copy and never runs it.',
      h('div', {}, h('button', { class: 'btn primary', onclick: () => quiet(importMod('file')) }, 'Import a mod'))));
  return h('div', { class: 'split', id: 'mods-split' },
    h('div', { class: 'inst-list', role: 'listbox', 'aria-label': 'Mods' }, list.length ? list.map((x) =>
      h('button', { class: 'inst-item' + (x.lid === S.modSel ? ' selected' : ''), role: 'option', 'aria-selected': x.lid === S.modSel ? 'true' : 'false', 'data-lid': x.lid,
        onclick: () => { S.modSel = x.lid; renderMods(); } },
        h('span', { class: 'ii-main' }, h('b', {}, x.name), h('small', {}, [x.version, x.category].filter(Boolean).join(' · ') || x.inspection.kind)),
        (activeModPreset() || { items: [] }).items.some((i) => i.lid === x.lid) ? h('span', { class: 'tag mine' }, 'In preset') : h('span'),
        modBadge(x.compat))) : h('p', { class: 'dim small-text' }, 'No mods match these filters.')),
    sel ? modDetail(sel) : null);
}
function modDetail(x) {
  const fact = (k, v) => (v === null || v === undefined || v === '' ? null : [h('dt', {}, k), h('dd', {}, v)]);
  const roles = Object.entries(x.inspection.roles || {}).map(([k, n]) => n + ' ' + k).join(', ');
  const signed = [...new Set(x.inspection.files.filter((f) => f.signature).map((f) => f.signature))].join('; ');
  const presetsOwn = S.mods.presets.filter((p) => !p.locked);
  const usable = x.security !== 'blocked';
  return h('div', { class: 'inst-detail mod-detail', id: 'mod-detail', 'data-lid': x.lid },
    h('div', { class: 'inst-head' }, h('h2', { class: 'mod-title' }, x.name, x.version ? h('small', {}, ' ' + x.version) : null), h('span', { class: 'spacer' }),
      secBadge(x.security), modBadge(x.compat, 'mod-compat')),
    x.description ? h('p', { class: 'd-desc' }, x.description) : null,
    h('ol', { class: 'mod-steps', 'aria-label': 'Progress' }, x.lifecycle.map((s) => h('li', { class: s.done ? 'done' : '' }, s.step))),
    h('dl', { class: 'facts inst-facts' },
      fact('Mod id', x.id), fact('Author', x.author || 'Not stated'), fact('Category', x.category), fact('Licence', x.licence || 'Not stated'),
      fact('Source', x.source ? h('button', { class: 'link-btn', id: 'mod-source', title: 'Opens ' + x.source + ' in your browser', onclick: () => quiet(modsCall({ action: 'open_source', lid: x.lid })) }, x.source) : 'Not stated'),
      fact('Imported from', h('span', { class: 'mono' }, x.original || x.original_name)), fact('Imported', fmtDate(x.imported)),
      fact('Package', x.inspection.kind + ' · ' + fmtBytes(x.inspection.packed) + (x.inspection.unpacked !== x.inspection.packed ? ' (' + fmtBytes(x.inspection.unpacked) + ' unpacked)' : '')),
      fact('SHA-256', h('span', { class: 'mono hash', title: x.inspection.sha256 }, x.inspection.sha256)),
      fact('Files', roles || '—'), fact('Signatures', signed || null),
      fact('Multiplayer use', x.compat.multiplayer), fact('Evidence', x.compat.evidence === 'sixm-verified' ? 'Verified by SixM' : x.compat.evidence === 'declared' ? 'Declared by the author only' : 'None')),
    x.compat.reasons.length ? h('div', { class: 'note' + (['blocked', 'quarantined', 'unsupported_host', 'unsupported_build', 'missing_dependency'].includes(x.compat.state) ? ' bad' : ''), id: 'mod-reasons' },
      x.compat.reasons.map((r) => h('div', {}, r))) : null,
    h('section', { class: 'gfx-group' }, h('h2', {}, 'Hosts and game builds'),
      h('div', { class: 'mod-matrix' }, h('div', { class: 'mm-head' }, h('span', {}, 'Host'), h('span', {}, 'Versions'), h('span', {}, 'Game builds'), h('span', {}, 'State')),
        x.matrix.map((r) => h('div', { class: 'mm-row' }, h('b', {}, r.host === 'larp' ? 'Larp' : r.host === 'vodka' ? 'VODKA' : 'Whiplash'), h('span', {}, r.versions),
          h('span', {}, r.builds.length ? r.builds.join(', ') : '—'), h('span', {}, r.state)))),
      h('p', { class: 'dim small-text' }, 'What a package’s author declares is not verification. SixM marks a package Compatible only after checking it itself.')),
    x.dependencies.length || x.conflicts.length || x.permissions.length ? h('section', { class: 'gfx-group' }, h('h2', {}, 'Dependencies and conflicts'),
      h('dl', { class: 'facts inst-facts' },
        fact('Needs', x.dependencies.length ? x.dependencies.map((d) => d.id + (d.version ? ' ' + d.version : '') + (d.present ? '' : ' (not in your library)')).join(', ') : null),
        fact('Conflicts with', x.conflicts.join(', ') || null), fact('Asks for', x.permissions.join(', ') || null))) : null,
    h('section', { class: 'gfx-group' }, h('h2', {}, 'Findings'),
      x.inspection.findings.length ? h('ul', { class: 'mod-findings', id: 'mod-findings' }, x.inspection.findings.map((f) => h('li', { class: f.severity }, h('b', {}, f.severity === 'block' ? 'Blocked' : f.severity === 'review' ? 'Review' : 'Note'), ' ', f.message)))
        : h('p', { class: 'dim small-text' }, 'SixM’s static checks found nothing to report.'),
      h('p', { class: 'dim small-text' }, 'These checks read the package; they do not run it and cannot prove it is safe.' + (x.note ? ' ' + x.note : ''))),
    usable && x.approval.approved ? h('section', { class: 'gfx-group' }, h('h2', {}, 'In presets'),
      presetsOwn.length ? h('div', { class: 'mod-presets' }, presetsOwn.map((p) => {
        const on = p.items.some((i) => i.lid === x.lid);
        return h('label', { class: 'check' }, h('input', { type: 'checkbox', checked: on, 'data-preset': p.id, onchange: () => quiet(modsCall({ action: on ? 'preset_remove' : 'preset_add', preset: p.id, lid: x.lid }, on ? 'Removed from ' + p.name : 'Added to ' + p.name)) }), p.name);
      })) : h('p', { class: 'dim small-text' }, 'Create a preset on the Presets tab.')) : null,
    h('div', { class: 'mod-actions' },
      usable ? (x.approval.approved
        ? h('button', { class: 'btn', id: 'mod-unapprove', onclick: () => quiet(modsCall({ action: 'unapprove', lid: x.lid }, 'Approval withdrawn')) }, 'Withdraw approval')
        : h('button', { class: 'btn primary', id: 'mod-approve', onclick: () => quiet(approveMod(x)) }, 'Approve for my presets')) : null,
      h('button', { class: 'btn quiet', id: 'mod-revalidate', onclick: () => quiet(modsCall({ action: 'revalidate', lid: x.lid }, 'Checked again')) }, 'Check again'),
      S.mods.scanner && x.stored ? h('button', { class: 'btn quiet', id: 'mod-scan', onclick: () => quiet(modsCall({ action: 'scan', lid: x.lid }, 'Scanning with ' + S.mods.scanner + '…')) }, 'Scan with ' + S.mods.scanner) : null,
      x.stored ? h('button', { class: 'btn quiet', id: 'mod-open', onclick: () => quiet(modsCall({ action: 'open_location', lid: x.lid })) }, 'Library folder') : null,
      h('span', { class: 'spacer' }),
      h('button', { class: 'btn quiet danger-text', id: 'mod-remove', onclick: async () => {
        if (await modal({ title: 'Remove ' + x.name + ' from SixM?', text: 'SixM deletes its own copy and removes it from your presets. Your original ' + (x.original_name || 'file') + ' is not touched.', ok: 'Remove', danger: true }))
          { await modsCall({ action: 'remove', lid: x.lid }, 'Removed from your library'); S.modSel = null; renderMods(); }
      } }, 'Remove imported copy')));
}
function modsPresets() {
  const m = S.mods;
  if (!m.presets.some((p) => p.id === S.modPresetSel)) S.modPresetSel = m.active_preset;
  const row = (p) => h('div', { class: 'preset-row' + (p.id === S.modPresetSel ? ' selected' : ''), 'data-preset': p.id, onclick: (e) => { if (e.target.closest('button')) return; S.modPresetSel = p.id; renderMods(); } },
    h('div', { class: 'p-main' }, h('b', {}, p.name, m.default_preset === p.id ? h('span', { class: 'tag mine' }, 'Default') : null, m.active_preset === p.id ? h('span', { class: 'tag' }, 'This installation') : null,
      p.check.problems ? h('span', { class: 'tag incompatible' }, p.check.problems + ' not usable') : null),
      h('small', {}, p.locked ? p.about : (p.items.length ? p.items.length + ' package' + (p.items.length === 1 ? '' : 's') : 'No packages') + (p.installs ? ' · ' + p.installs + ' installation' + (p.installs === 1 ? '' : 's') : ''))),
    h('div', { class: 'p-actions' },
      m.active_preset !== p.id && m.install ? h('button', { class: 'btn small quiet', onclick: () => quiet(modPresetMenu(p, 'use')) }, 'Use here') : null,
      m.default_preset !== p.id ? h('button', { class: 'btn small quiet', onclick: () => quiet(modPresetMenu(p, 'default')) }, 'Make default') : null,
      h('button', { class: 'btn small quiet', onclick: () => quiet(modPresetMenu(p, 'duplicate')) }, 'Duplicate'),
      p.locked ? null : h('button', { class: 'btn small quiet', onclick: () => quiet(modPresetMenu(p, 'rename')) }, 'Rename'),
      h('button', { class: 'btn small quiet', onclick: () => quiet(modPresetMenu(p, 'export')) }, 'Export'),
      p.locked ? null : h('button', { class: 'btn small quiet', onclick: () => quiet(modPresetMenu(p, 'delete')) }, 'Delete')));
  const sel = modPreset(S.modPresetSel);
  return [h('section', { class: 'gfx-group', id: 'mod-presets' },
      h('div', { class: 'section-head' }, h('h2', {}, 'Mod presets'),
        h('button', { class: 'link', id: 'mod-preset-import', onclick: () => quiet(modPresetMenu(null, 'import')) }, 'Import…'),
        h('button', { class: 'link', id: 'mod-preset-new', style: 'margin-left:0', onclick: () => quiet(modPresetMenu(null, 'create')) }, 'New preset')),
      h('p', { class: 'dim small-text', style: 'margin:0 0 6px' }, 'An installation uses its own preset or the default. Exported presets list package ids, versions and hashes only: no files, paths, commands or accounts.'),
      h('div', { class: 'preset-list' }, m.presets.map(row))),
    sel ? h('section', { class: 'gfx-group', id: 'mod-preset-items' }, h('h2', {}, sel.name),
      sel.items.length ? h('div', { class: 'preset-list' }, sel.check.items.map((it) => h('div', { class: 'preset-row' },
        h('div', { class: 'p-main' }, h('b', {}, it.name || it.lid, h('span', { class: 'compat ' + (it.ok ? 'supported' : COMPAT_CLASS[it.state] || 'incomplete') }, it.ok ? 'Usable' : it.label)), h('small', {}, it.reason)),
        sel.locked ? null : h('div', { class: 'p-actions' }, h('button', { class: 'btn small quiet', onclick: () => quiet(modsCall({ action: 'preset_remove', preset: sel.id, lid: it.lid }, 'Removed from ' + sel.name)) }, 'Remove')))))
        : h('p', { class: 'dim small-text' }, sel.locked ? 'Clean Multiplayer never contains extensions. Every server accepts it.' : 'Approve a package on the Library tab, then tick this preset in its details.')) : null];
}
function modsAbout() {
  return h('div', { class: 'mods-about' },
    h('section', { class: 'gfx-group' }, h('h2', {}, 'How mods are checked'),
      h('p', { class: 'muted small-text' }, 'SixM copies a mod into its library, checks its files and refuses programs and scripts. It never runs it or changes your original. You approve it, then add it to a preset.')),
    h('section', { class: 'gfx-group' }, h('h2', {}, 'Multiplayer'),
      h('p', { class: 'muted small-text' }, 'Each server says which mods it allows; SixM checks your preset before you join.'),
      h('p', { class: 'muted small-text' }, 'Native mods (.asi, .dll) are not loaded online yet. Money, vehicles and the like come from the server, never from a mod.')));
}

// Join with a mod preset the server does not permit: choose, never bypass.
function modChoice(s, check) {
  return new Promise((resolve) => {
    const root = $('#modal-root');
    const done = (v) => { openDialog = null; fill(root); document.removeEventListener('keydown', key, true); resolve(v); };
    const key = (e) => { if (e.key === 'Escape') { e.stopPropagation(); done(null); } };
    dialogOpens(() => done(null));
    document.addEventListener('keydown', key, true);
    const blocked = check.check.items.filter((i) => !i.allowed);
    const others = check.compatible.filter((p) => p.id !== check.preset);
    fill(root, h('div', { class: 'modal-back', onclick: (e) => { if (e.target === e.currentTarget) done(null); } },
      h('div', { class: 'modal wide', role: 'dialog', lang: tr.language, 'aria-modal': 'true', 'aria-label': tr('mods.label'), id: 'mods-choice' },
        h('h2', {}, tr('mods.title', { server: s.name })),
        h('p', { class: 'muted' }, tr('mods.rules', { rules: tr.said(check.policy.label), summary: tr.said(check.check.summary) })),
        h('ul', { class: 'mod-findings' }, blocked.map((i) => h('li', { class: 'block' }, h('b', {}, i.name), ' ', tr.said(i.reason)))),
        h('p', { class: 'dim small-text' }, tr('mods.about')),
        h('div', { class: 'choice-list' },
          others.map((p) => h('button', { class: 'btn' + (p.id === 'clean' ? ' primary' : ''), 'data-choice': p.id, onclick: () => done({ mods_preset: p.id }) }, tr('mods.join', { preset: p.name }))),
          blocked.length ? h('button', { class: 'btn', id: 'mods-choice-disable', onclick: () => done({ mods_exclude: blocked.map((i) => i.lid) }) },
            tr('mods.off', { name: blocked.length === 1 ? blocked[0].name : tr('mods.off.many', { n: blocked.length }) })) : null),
        h('div', { class: 'modal-actions' }, h('button', { class: 'btn quiet', id: 'mods-choice-back', onclick: () => done(null) }, tr('mods.back'))))));
    setTimeout(() => $('#mods-choice-back').focus(), 0);
  });
}

// Server-sent game content: asked once per server and content version (stream-consent.js decides when again). The launcher
// keeps the answers (launcher.json): nothing the page stores itself outlives the window.
function streamChoice(s) {
  const o = s.stream, fmtSize = StreamConsent.size;
  const never = !!S.settings.stream_never;
  const kept = never ? null : StreamConsent.remembered(s.stream_answer, o);
  if (kept) return Promise.resolve(kept);
  // Settings > Privacy: never download. A server whose content is needed to play still asks.
  if (never && !(o.required_bytes > 0)) return Promise.resolve('none');
  return new Promise((resolve) => {
    const root = $('#modal-root');
    const remember = h('input', { type: 'checkbox', id: 'stream-remember', checked: true });
    const done = (v) => {
      openDialog = null;
      fill(root);
      document.removeEventListener('keydown', key_, true);
      if (v !== null && remember.checked && !never) {
        s.stream_answer = StreamConsent.record(o, v);
        msix.request('launcher.stream_answer', { id: s.id, ...s.stream_answer }).catch((e) => toast(e.message, 'bad')); // this join only
      }
      resolve(v);
    };
    const key_ = (e) => { if (e.key === 'Escape') { e.stopPropagation(); done(null); } };
    dialogOpens(() => done(null));
    document.addEventListener('keydown', key_, true);
    const files = [['sound', o.sounds], ['texture', o.textures], ['model', o.models]].filter(([, n]) => n > 0)
      .map(([k, n]) => tr.count('stream.' + k, n)).join(', ');
    const needed = o.required_bytes > 0;
    fill(root, h('div', { class: 'modal-back', onclick: (e) => { if (e.target === e.currentTarget) done(null); } },
      h('div', { class: 'modal wide', role: 'dialog', lang: tr.language, 'aria-modal': 'true', 'aria-label': tr('stream.label'), id: 'stream-choice' },
        h('h2', {}, tr('stream.title', { server: s.name })),
        h('p', {}, tr(needed ? 'stream.size.needed' : 'stream.size', { size: fmtSize(o.bytes), files, needed: fmtSize(o.required_bytes) })),
        h('p', { class: 'muted small-text' }, tr('stream.text')),
        h('label', { class: 'small-text' }, remember, tr('stream.remember')),
        h('div', { class: 'choice-list' },
          h('button', { class: 'btn primary', id: 'stream-all', onclick: () => done('all') }, tr('stream.all')),
          needed && o.required_bytes < o.bytes ? h('button', { class: 'btn', id: 'stream-required', onclick: () => done('required') }, tr('stream.required', { size: fmtSize(o.required_bytes) })) : null,
          needed ? null : h('button', { class: 'btn', id: 'stream-none', onclick: () => done('none') }, tr('stream.none'))),
        h('div', { class: 'modal-actions' }, h('button', { class: 'btn quiet', id: 'stream-back', onclick: () => done(null) }, needed ? tr('stream.leave') : tr('stream.back'))))));
    setTimeout(() => $('#stream-all').focus(), 0);
  });
}

// The server's advertised modification rules and the player's preset against them, in server details.
function modsNote(s) {
  const p = s.mods || {}, c = S.modCheck.get(s.id), pre = activeModPreset();
  const lines = [];
  if (p.advertised && p.extensions) lines.push(h('div', {}, 'Permits: ' + (p.allowed.length ? p.allowed.map((a) => a.id + (a.versions.length ? ' ' + a.versions.join('/') : '')).join(', ') : '') +
    (p.categories.length ? (p.allowed.length ? '; ' : '') + p.categories.join(', ') + ' extensions' : '') + (!p.allowed.length && !p.categories.length ? 'nothing listed' : '') + '.'));
  if (p.gameplay && p.gameplay.length) lines.push(h('div', {}, 'Server-granted gameplay: ' + p.gameplay.join(', ') + '.'));
  if (p.restricted && p.restricted.length) lines.push(h('div', {}, 'Restricted: ' + p.restricted.join(', ') + '.'));
  if (p.note) lines.push(h('div', {}, p.note));
  if (pre && pre.items.length && c) lines.push(h('div', { id: 'detail-mods-check' }, h('b', {}, pre.name + ': '), c.check.summary));
  if (!lines.length) return null;
  const bad = c && c.check.state === 'prohibited' && pre && pre.items.length;
  return h('div', { class: 'note' + (bad ? ' bad' : ''), id: 'detail-mods' }, lines, h('div', { class: 'dim small-text', style: 'margin-top:4px' }, 'Checked by the launcher from what the server advertises. The server makes the final decision.'));
}

// ---- diagnostics --------------------------------------------------------------------------------
// Recent errors with their SixM codes, installation checks and a support bundle the player reviews before sharing.
async function loadDiagnostics() {
  S.support = await msix.request('launcher.support', { action: 'state' });
  try { const d = await msix.request('launcher.diagnostics'); S.log = d.log; } catch { /* the log is optional here */ }
  if (S.page === 'diagnostics') renderDiagnostics();
}
function renderDiagnostics() {
  const page = $('#page-diagnostics');
  const d = S.support || {}, errors = d.errors || [];
  const row = (k, v) => h('div', {}, h('small', {}, k), h('b', {}, v));
  const id = S.install && S.install.active;
  fill(page,
    h('div', { class: 'page-head' }, h('h1', {}, 'Diagnostics'), h('span', { class: 'spacer' }),
      h('button', { class: 'btn small', onclick: () => quiet(loadDiagnostics()) }, 'Refresh')),
    h('div', { class: 'session-strip' },
      row('Launcher', d.launcher || '—'), row('Runtime files', d.runtime_trusted ? 'verified' : 'not verified'),
      row('Installation', d.install || 'none selected'), row('Host', d.host ? d.host + (d.host_present ? '' : ' (missing)') : '—'),
      row('Game folder', d.install ? (d.game_present ? 'found' : 'missing') : '—'), row('Connection', d.connection || '—')),
    h('section', { class: 'group compact' }, h('h2', {}, 'Fix problems'),
      h('div', { class: 'path-row' },
        h('button', { class: 'btn', disabled: !id, onclick: () => quiet(validateInstall(id)) }, 'Verify installation'),
        h('button', { class: 'btn', disabled: !id, onclick: () => quiet(installAct({ action: 'content_repair', id })) }, 'Repair Online content'),
        h('button', { class: 'btn', onclick: () => quiet(act('launcher.support', { action: 'open_logs' })) }, 'Open logs folder'))),
    h('section', { class: 'group compact' }, h('h2', {}, 'Recent errors'),
      errors.length ? h('div', { class: 'diag-errors' }, ...errors.map((e) => h('div', { class: 'diag-error' },
        h('div', {}, h('b', {}, e.code), h('span', { class: 'dim small-text' }, ' ' + e.at.replace('T', ' ').replace('Z', ' UTC'))),
        h('p', {}, e.message),
        h('button', { class: 'btn quiet small', onclick: () => quiet(act('launcher.copy_text', { text: e.code + ' (' + e.at + ', launcher ' + (d.launcher || '') + ')\n' + e.message }, 'Error details copied')) }, 'Copy details'))))
        : h('p', { class: 'dim' }, 'No errors since the launcher started.')),
    h('section', { class: 'group compact' }, h('h2', {}, 'Launcher log'),
      (S.log || []).length ? h('pre', { class: 'diag-log' }, (S.log || []).slice(-60).map((l) => (l.at || '') + '  ' + (l.source || '') + '  ' + (l.text || '')).join('\n'))
        : h('p', { class: 'dim' }, 'Nothing logged yet.')),
    h('section', { class: 'group compact' }, h('h2', {}, 'Support bundle'),
      h('p', {}, 'Collects recent SixM logs, versions and errors into a folder in Downloads. E-mail addresses, passwords, tokens and your Windows user name are removed. Nothing is uploaded: read the folder, then send it to SixM support with the error code.'),
      h('button', { class: 'btn primary', onclick: () => quiet(act('launcher.support', { action: 'bundle' }).then((r) => toast('Support folder ready (' + r.redactions + ' items removed). Review it before sharing.', 'good'))) }, 'Generate support bundle')));
}

// ---- performance (B011) ----------------------------------------------------------------------
// Real measurements only. What no supported interface reports is shown as unavailable, with why.
let perfTimer = null;
function watchPerformance(on) {
  if (on && !perfTimer) {
    const tick = () => quiet(msix.request('launcher.performance', { action: 'watch' }).then((p) => { S.perf = p; if (S.page === 'performance') renderPerformance(); }));
    tick();
    perfTimer = setInterval(tick, 3000); // a lease; samples arrive as launcher.performance events
  } else if (!on && perfTimer) {
    clearInterval(perfTimer);
    perfTimer = null;
    quiet(msix.request('launcher.performance', { action: 'stop' }));
  }
}
function spark(values, max = 100) {
  const pts = values.map((v, i) => [i, v]).filter(([, v]) => v != null);
  if (pts.length < 5) return null;
  const n = values.length - 1 || 1;
  const d = pts.map(([i, v], j) => (j ? 'L' : 'M') + (i / n * 100).toFixed(1) + ' ' + (28 - Math.min(v, max) / max * 26).toFixed(1)).join(' ');
  return h('div', { class: 'spark', html: '<svg viewBox="0 0 100 30" preserveAspectRatio="none" aria-hidden="true"><path d="' + d + '"/></svg>' });
}
const pct = (v) => (v == null ? null : v.toFixed(v < 10 ? 1 : 0) + ' %');
function tile(label, value, sub, opts = {}) {
  const off = value == null;
  return h('div', { class: 'metric' + (off ? ' unavailable' : ''), title: off && opts.why ? opts.why : opts.title || '' },
    h('div', { class: 'm-label' }, label),
    h('div', { class: 'm-value num' }, off ? 'Unavailable' : value),
    h('div', { class: 'm-sub' }, off ? (opts.short || 'Not reported') : sub || ''),
    off ? null : opts.spark || null);
}
function renderPerformance() {
  const page = $('#page-performance');
  const p = S.perf || {}, l = p.latest || {}, s = p.session || {}, avg = p.average || {}, un = p.unavailable || {};
  const hist = p.history || [];
  const live = S.connection.state === 'connected';
  const game = l.game_pid != null;
  const avgSub = (a) => (a == null ? 'instant' : 'instant · 1 min avg ' + pct(a));
  fill(page,
    h('div', { class: 'page-head' }, h('h1', {}, 'Performance'), h('span', { class: 'spacer' }),
      h('span', { class: 'dim small-text' }, p.sampling ? 'Sampling once a second while this page is open' : 'Paused')),
    h('div', { class: 'session-strip', id: 'perf-session' },
      [['Session', live ? 'Playing ' + (s.server || '') : busy() ? (S.connection.detail || 'Joining') : 'Not playing'],
       ['Duration', s.duration_s != null ? fmtUptime(s.duration_s) : '—'],
       ['Installation', s.install || '—'], ['Host', s.host ? s.host + (s.version ? ' ' + s.version : '') : '—'],
       ['Preset', s.preset || '—'], ['Runtime', s.readiness ? s.readiness.replace(/_/g, ' ') : live ? 'ready' : '—'],
       ['Admission', live ? 'admitted' : busy() ? s.detail || '—' : '—']].map(([k, v]) => h('div', {}, h('small', {}, k), h('b', {}, v)))),
    h('section', { class: 'perf-group' }, h('h2', {}, 'Game'),
      h('div', { class: 'metrics' },
        tile('Frame rate', null, null, { why: un.fps, short: 'No host interface' }),
        tile('Frame time', null, null, { why: un.frame_time, short: 'No host interface' }),
        tile('1% lows', null, null, { why: un.lows, short: 'No host interface' }),
        tile('Game CPU', pct(l.game_cpu), avgSub(avg.game_cpu), { why: 'The game is not running.', short: game ? 'Measuring…' : 'Game not running', spark: spark(hist.map((x) => x.game_cpu)) }),
        tile('Game GPU', pct(l.game_gpu), avgSub(avg.game_gpu), { why: 'The game is not running, or Windows GPU counters are unavailable.', short: game ? 'No GPU counters' : 'Game not running', spark: spark(hist.map((x) => x.game_gpu)) }),
        tile('Game memory', l.game_memory != null ? fmtGiB(l.game_memory) : null, 'private, instant', { short: game ? 'Not reported' : 'Game not running' }),
        tile('Game video memory', l.game_gpu_memory != null ? fmtGiB(l.game_gpu_memory) : null, 'dedicated, instant', { short: game ? 'No GPU counters' : 'Game not running' })),
      h('p', { class: 'dim small-text' }, un.fps || '')),
    h('section', { class: 'perf-group' }, h('h2', {}, 'System'),
      h('div', { class: 'metrics' },
        tile('CPU', pct(l.system_cpu), avgSub(avg.system_cpu), { spark: spark(hist.map((x) => x.cpu)) }),
        tile('Memory', l.memory_used != null ? fmtGiB(l.memory_used) + ' / ' + fmtGiB(l.memory_total) : null, 'in use, instant'),
        tile('GPU', pct(l.gpu), avgSub(avg.gpu) + ' · all applications', { short: 'No GPU counters', spark: spark(hist.map((x) => x.gpu)) }),
        tile('Video memory', l.gpu_memory != null ? fmtGiB(l.gpu_memory) : null, 'dedicated, all applications', { short: 'No GPU counters' }))),
    h('section', { class: 'perf-group' }, h('h2', {}, 'Multiplayer'),
      h('div', { class: 'metrics' },
        tile('Connection', { idle: 'Not connected', launching: 'Starting', handshaking: 'Joining', connected: 'Connected', disconnecting: 'Leaving', failed: 'Failed' }[s.state] || s.state, s.server || ''),
        tile('Latency', s.ping_ms != null && (live || busy()) ? s.ping_ms + ' ms' : null, s.ping_checked_at ? 'status query, ' + fmtClock(s.ping_checked_at) : '', { short: live ? 'Measuring…' : 'Not connected' }),
        tile('Players on server', s.players != null && (live || busy()) ? s.players + (s.max_players ? ' / ' + s.max_players : '') : null, 'server status', { short: live ? 'Not reported' : 'Not connected' }),
        tile('Packet loss', null, null, { why: un.packet_loss, short: 'Not reported yet' }),
        tile('Streamed players', p.streamed_players != null ? String(p.streamed_players) : null, 'nearby, instant', { why: un.streamed_players, short: live ? 'Not reported yet' : 'Not connected' }),
        tile('Streamed entities', null, null, { why: un.streamed_entities, short: 'Not reported yet' }),
        tile('Streamed vehicles', null, null, { why: un.streamed_vehicles, short: 'Not reported yet' })),
      h('p', { class: 'dim small-text' }, (un.packet_loss || '') + ' Hover an unavailable value for the reason.')),
    h('div', { class: 'folder-row' },
      h('button', { class: 'btn small', onclick: () => quiet(exportDiagnostics()) }, 'Export diagnostic report'),
      S.install.active ? h('button', { class: 'btn small quiet', onclick: () => quiet(act('launcher.installation_folder', { id: S.install.active, which: 'logs' })) }, 'Open session logs') : null));
}

// ---- account (B005, B008) -------------------------------------------------------------------
// Avatars: "sixm-avatar:v1:<emblem>:<colour>", drawn exactly as the website draws them (the same
// emblems and colours). The markup below is constant; the monogram letter is escaped.
const AVATAR_COLOURS = { pink: '#d92f66', orange: '#d9562a', gold: '#b87410', violet: '#8a3fa1', teal: '#13897e', blue: '#3460cc', green: '#1f8f5c', slate: '#4b3d58' };
const EMBLEMS = {
  sun: '<path fill="#fff" d="M17 40a15 15 0 0 1 30 0z"/><path fill="none" stroke="#fff" stroke-width="3.2" stroke-linecap="round" d="M12 46h40M19 52h26"/>',
  peak: '<path fill="#fff" d="M9 48 25 21l8 12 6-8 16 23z"/>',
  wave: '<path fill="none" stroke="#fff" stroke-width="4" stroke-linecap="round" d="M12 27c5-6 10-6 15 0s10 6 15 0 7-5 10-3M12 39c5-6 10-6 15 0s10 6 15 0 7-5 10-3"/>',
  orbit: '<circle cx="32" cy="32" r="8" fill="#fff"/><ellipse cx="32" cy="32" rx="22" ry="9" fill="none" stroke="#fff" stroke-width="3" transform="rotate(-25 32 32)"/>',
  spark: '<path fill="#fff" d="M32 10c2 14 6 18 20 22-14 4-18 8-20 22-2-14-6-18-20-22 14-4 18-8 20-22z"/>',
  diamond: '<path fill="none" stroke="#fff" stroke-width="4" stroke-linejoin="round" d="M32 13 51 32 32 51 13 32z"/><path fill="#fff" d="M32 25 39 32 32 39 25 32z"/>',
  ring: '<circle cx="32" cy="32" r="18" fill="none" stroke="#fff" stroke-width="4"/><circle cx="32" cy="32" r="7" fill="none" stroke="#fff" stroke-width="4"/>',
};
const escText = (t) => String(t).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[c]);
function avatarMarkup(avatar, name) {
  const [, , emblem = 'monogram', colour = 'pink'] = String(avatar || '').split(':');
  const bg = AVATAR_COLOURS[colour] || AVATAR_COLOURS.pink;
  const letter = escText((Array.from(String(name || '').trim())[0] || '?').toUpperCase());
  const mark = EMBLEMS[emblem] || '<text x="32" y="34" text-anchor="middle" dominant-baseline="middle" font-family="Segoe UI Variable Display, Segoe UI, sans-serif" font-weight="700" font-size="30" fill="#fff">' + letter + '</text>';
  return '<svg class="pic" viewBox="0 0 64 64" aria-hidden="true"><rect width="64" height="64" rx="14" fill="' + bg + '"/>' + mark + '</svg>';
}
const avatarEl = (a, cls = '') => h('span', { class: 'avatar pic-avatar ' + cls, html: avatarMarkup(a.avatar, a.display_name) });
// 0.2.41 privacy: ids show as a short hint, emails and the full id only while hovered or focused (.secret).
const idHint = (id) => { const t = String(id || ''); return t.length > 4 ? '\u2026' + t.slice(-4) : t; };
const secret = (text, attrs = {}) => h('span', { class: 'secret', tabindex: '0', title: 'Hover to show', ...attrs }, text);
// 0.2.41 Switch account: the accounts signed in on this PC (launcher.account "saved"). Switching and adding wait while
// the game, a join or Prepare runs (the backend says why).
async function switchAccount(id) {
  S.accountError = '';
  try {
    const r = await accountAct({ action: 'switch', id });
    if (r && r.needs_sign_in) { // its session ended: sign in again, prefilled where the form has an email
      S.accountAdding = { again: r.display_name || tr('account.saved.that') };
      if (r.email) { S.accountEmail = r.email; S.accountView = 'sign_in'; } else S.accountView = 'browser';
      renderAccount();
    } else if (r && r.state === 'signed_in') toast(tr('account.switched', { name: r.display_name }), 'good');
  } catch { /* shown */ }
}
async function addAccount() {
  S.accountError = '';
  try {
    await accountAct({ action: 'add' });
    S.accountAdding = {};
    S.accountView = 'browser';
    renderAccount();
  } catch { /* shown */ }
}
function savedAccountRows(a) {
  const signedIn = a.state === 'signed_in';
  return (a.saved || []).map((x) => {
    const current = signedIn && x.id === a.player_id;
    return h('div', { class: 'setting saved-acct' + (current ? ' current' : ''), 'data-hint': x.hint },
      avatarEl(x),
      h('div', { class: 's-text' }, h('b', {}, x.display_name || tr('account.saved.unnamed')),
        h('small', {}, tr(current ? 'account.saved.current' : x.expired ? 'account.saved.expired' : 'account.saved.id', { id: x.hint }))),
      h('div', { class: 's-ctl' },
        current ? h('span', { class: 'muted small-text' }, tr('account.saved.in_use')) :
          h('button', { class: 'btn', disabled: S.accountBusy, onclick: () => switchAccount(x.id) }, tr(x.expired ? 'account.saved.sign_in' : 'account.switch.to')),
        current ? null : h('button', { class: 'btn quiet', disabled: S.accountBusy, title: tr('account.saved.remove.about'),
          onclick: () => { S.accountError = ''; quiet(accountAct({ action: 'forget', id: x.id }, tr('account.saved.removed'))); } }, tr('account.saved.remove'))));
  });
}
function switchAccountGroup(a) {
  const n = (a.saved || []).length, full = n >= (a.saved_max || 5);
  return h('section', { class: 'group', id: 'acct-switch' }, h('h2', {}, tr('account.switch')),
    savedAccountRows(a),
    settingRow(tr('account.add'), full ? tr('account.said.full')
      : tr('account.add.about'),
      h('button', { class: 'btn', id: 'acct-add', disabled: S.accountBusy || full, onclick: () => addAccount() }, tr('account.add.button'))));
}
function renderAccountNav() {
  const a = S.account;
  const signedIn = a.state === 'signed_in';
  $('#nav-account').hidden = a.state === 'unavailable';
  $('#nav-avatar').innerHTML = signedIn ? avatarMarkup(a.avatar, a.display_name) : ICON.user;
  $('#nav-avatar').classList.toggle('pic-avatar', signedIn);
  $('#nav-avatar').classList.toggle('empty', !signedIn);
  $('#nav-account-name').textContent = signedIn ? a.display_name : tr(a.state === 'checking' ? 'nav.signing_in' : 'nav.sign_in');
  $('#nav-account-sub').textContent = signedIn ? 'ID ' + idHint(a.player_id) : tr(a.state === 'offline' ? 'nav.offline' : 'nav.sixm');
}
function accountSignInText(s) {
  const a = S.account;
  if (s && s.accounts === false) return S.settings.login ? 'development: ' + S.settings.login.replace(/^synthetic:/, '') + ' (no SixM accounts here)' : 'this server does not take SixM accounts';
  if (a.state === 'signed_in') return 'SixM account (' + a.display_name + ')';
  if (S.settings.login) return 'development: ' + S.settings.login.replace(/^synthetic:/, '');
  return 'not signed in (joins without a character)';
}
async function checkAccountAvailability() {
  const issuer = S.account.service;
  try {
    await msix.request('launcher.account', { action: 'check_browser' });
    if (S.accountErrorCode === 'accounts_closed') S.accountError = '';
  } catch (e) {
    if (e.code !== 'accounts_closed' || issuer !== S.account.service) return;
    S.accountError = e.message;
    S.accountErrorCode = e.code;
  }
  if (S.page === 'account') renderAccount();
}
async function accountAct(args, okText) {
  S.accountBusy = true;
  renderAccount();
  try {
    const r = await msix.request('launcher.account', args);
    if (okText) toast(okText, 'good');
    return r;
  } catch (e) {
    S.accountError = e.message || String(e);
    S.accountErrorCode = e.code;
    throw e;
  } finally {
    S.accountBusy = false;
    renderAccount();
  }
}
function field(label, input) { return h('label', { class: 'field wide' }, label, input); }
// The account service cannot be reached (connection_check.hpp): what is in the way and what to try, never only an error number.
function accountProblem() {
  const p = S.account.problem;
  if (!p) return null;
  const again = async () => {
    S.accountError = '';
    S.accountBusy = true; render();
    try { await msix.request('launcher.account', { action: S.account.state === 'signed_out' ? 'check_browser' : 'refresh' }); } catch { /* the panel says why */ }
    S.accountBusy = false; render();
  };
  return h('div', { class: 'problem', id: 'account-problem', role: 'alert', lang: tr.language },
    h('h2', {}, tr.said(p.title)), h('p', {}, tr.said(p.text)),
    h('ol', {}, p.steps.map((s) => h('li', {}, tr.said(s)))),
    h('div', { class: 'problem-foot' },
      h('button', { class: 'btn primary small', id: 'problem-retry', disabled: S.accountBusy, onclick: () => quiet(again()) }, tr(S.accountBusy ? 'problem.checking' : 'problem.retry')),
      h('button', { class: 'btn small', id: 'problem-copy', title: p.detail, onclick: () => quiet(act('launcher.copy_text', { text: p.detail }, tr('problem.copied'))) }, tr('problem.copy'))));
}
function renderAccount() {
  const page = $('#page-account');
  if (!page) return;
  page.lang = tr.language;
  page.setAttribute('aria-label', tr('account.title'));
  const a = S.account;
  const problem = accountProblem();
  const err = problem || (S.accountError ? h('div', { class: 'note bad', id: 'account-error' }, tr.said(S.accountError),
    a.development && S.accountErrorCode === 'unverified' ? h('button', { class: 'btn small', style: 'margin-left:10px', onclick: () => quiet(accountAct({ action: 'resend', email: S.accountEmail }, 'Verification email sent')) }, 'Send again') : null) : null);
  const card = (...kids) => h('div', { class: 'auth-card' }, h('img', { src: 'brand/logo.png', alt: '', class: 'auth-logo' }), kids);
  if (a.state === 'unavailable') {
    fill(page, h('div', { class: 'auth-wrap' }, card(h('h1', {}, tr('account.none.title')),
      h('p', { class: 'muted' }, tr('account.none.text')))));
    return;
  }
  if (a.state === 'signed_in' && !S.accountAdding) {
    const name = h('input', { type: 'text', id: 'acct-name', value: a.needs_public_username ? '' : a.display_name, maxlength: 24, 'aria-label': tr('account.username') });
    const save = () => { S.accountError = ''; return quiet(accountAct({ action: 'rename', name: name.value.trim() }, tr('account.username.saved'))); };
    name.addEventListener('keydown', (e) => { if (e.key === 'Enter') save(); });
    fill(page, h('div', { class: 'narrow' },
      h('div', { class: 'page-head' }, h('h1', {}, tr('account.title'))),
      h('div', { class: 'profile-head' },
        avatarEl(a, 'large'),
        h('div', {}, h('h2', {}, a.display_name), h('div', { class: 'muted' }, secret(a.email, { id: 'acct-email-shown', title: tr('account.hover') }), a.verified ? '' : tr('account.unverified'))),
        h('button', { class: 'btn', id: 'acct-manage', style: 'margin-left:auto', onclick: () => quiet(act('launcher.account', { action: 'open_web', page: 'account' })) }, tr('account.manage'))),
      err,
      switchAccountGroup(a),
      h('section', { class: 'group' }, h('h2', {}, tr('account.profile')),
        settingRow(tr('account.username'), a.needs_public_username ? tr('account.username.choose') : tr('account.username.about'), name, h('button', { class: 'btn', disabled: S.accountBusy, onclick: save }, tr('account.save'))),
        settingRow(tr('account.id'), tr('account.id.about'),
          h('code', { class: 'pid secret', id: 'acct-player-id', tabindex: '0', title: tr('account.hover') }, a.player_id),
          h('button', { class: 'btn quiet', onclick: () => quiet(act('launcher.copy_text', { text: a.player_id }, tr('account.id.copied'))) }, tr('account.copy'))),
        settingRow(tr('account.avatar'), tr('account.avatar.about'), avatarEl(a)),
        settingRow(tr('account.since'), null, h('span', { class: 'muted' }, new Date(a.member_since).toLocaleDateString(tr.language === 'en' ? [] : tr.language, { year: 'numeric', month: 'long', day: 'numeric' })))),
      h('section', { class: 'group' }, h('h2', {}, tr('account.servers')),
        h('p', { class: 'muted', style: 'margin:8px 0 0' }, tr('account.servers.about'))),
      h('section', { class: 'group' }, h('h2', {}, tr('account.session')),
        settingRow(tr('account.devices'), tr('account.devices.about'),
          h('button', { class: 'btn', onclick: () => quiet(act('launcher.account', { action: 'open_web', page: 'account' })) }, tr('account.devices.see'))),
        settingRow(tr('account.sign_out'), tr('account.sign_out.about'),
          h('button', { class: 'btn danger', id: 'acct-sign-out', disabled: S.accountBusy, onclick: () => quiet(accountAct({ action: 'sign_out' }, tr('account.signed_out'))) }, tr('account.sign_out'))))));
    return;
  }
  // B008: waiting for the browser.
  if (a.browser) {
    fill(page, h('div', { class: 'auth-wrap' }, card(
      h('h1', {}, tr('account.browser.title')),
      h('p', { class: 'muted' }, tr.nodes('account.browser.text', { button: h('b', {}, tr('account.browser.button')) })),
      h('div', { class: 'waiting', role: 'status' }, h('span', { class: 'spin' }), tr('account.browser.waiting')),
      h('button', { class: 'btn wide-btn', id: 'acct-browser-cancel', onclick: () => quiet(accountAct({ action: 'browser_cancel' })) }, tr('account.browser.cancel')),
      h('div', { class: 'auth-alt' }, tr.nodes('account.browser.closed', { copy: h('button', { class: 'link-btn', onclick: () => quiet(act('launcher.copy_text', { text: a.browser_url }, tr('account.browser.copied'))) }, tr('account.browser.copy')) }))),
      a.development ? h('div', { class: 'auth-dev' }, 'Development account service · ' + a.service) : null));
    return;
  }
  // Signed out: sign in through the browser (B008), or here with a password (B005 forms).
  const view = S.accountView;
  const adding = S.accountAdding;
  const title = adding ? (adding.again ? tr('account.sign_in.again', { name: adding.again }) : tr('account.add')) : tr('account.sign_in.title');
  const back = adding && a.state === 'signed_in' ? h('div', { class: 'auth-alt' }, h('button', { class: 'link-btn', id: 'acct-add-cancel',
    onclick: () => { S.accountAdding = null; S.accountError = ''; renderAccount(); } }, tr('account.sign_in.back', { name: a.display_name }))) : null;
  const others = a.state !== 'signed_in' && (a.saved || []).length ? h('div', { class: 'auth-saved' },
    h('h2', {}, tr('account.saved.title')), savedAccountRows(a)) : null;
  if (!a.development || view === 'browser') {
    fill(page, h('div', { class: 'auth-wrap' }, card(
      h('h1', {}, title),
      h('p', { class: 'muted' }, adding && !adding.again ? tr('account.sign_in.other')
        : adding ? tr('account.sign_in.ended', { name: adding.again })
        : (!problem && tr.said(a.message)) || tr('account.sign_in.text')), err,
      h('button', { class: 'btn primary large wide-btn', id: 'acct-browser', disabled: S.accountBusy, onclick: () => { S.accountError = ''; quiet(accountAct({ action: 'browser_sign_in' })); } },
        tr(S.accountBusy ? 'account.sign_in.opening' : 'account.sign_in.button')),
      h('div', { class: 'auth-alt' }, tr.nodes('account.sign_in.new', { create: h('button', { class: 'link-btn', id: 'acct-register-web', onclick: () => quiet(act('launcher.account', { action: 'open_web', page: 'register' })) }, tr('account.sign_in.create')) })),
      a.development && h('div', { class: 'auth-alt' }, h('button', { class: 'link-btn quiet-link', id: 'acct-use-password', onclick: () => { S.accountView = 'sign_in'; S.accountError = ''; renderAccount(); } }, 'Use email and password instead')),
      back, others),
      a.development ? h('div', { class: 'auth-dev' }, 'Development account service · ' + a.service) : null));
    return;
  }
  const email = h('input', { type: 'text', id: 'acct-email', value: S.accountEmail, placeholder: 'you@example.com', autocomplete: 'email', maxlength: 254, spellcheck: 'false' });
  email.addEventListener('input', () => { S.accountEmail = email.value.trim(); });
  const password = h('input', { type: 'password', id: 'acct-password', placeholder: view === 'sign_up' ? 'At least 10 characters' : '', maxlength: 128, autocomplete: view === 'sign_up' ? 'new-password' : 'current-password' });
  const busy = S.accountBusy;
  const submitOnEnter = (fn) => (e) => { if (e.key === 'Enter') fn(); };
  const switchTo = (v) => { S.accountView = v; S.accountError = ''; renderAccount(); };
  let body;
  if (view === 'sign_up') {
    const name = h('input', { type: 'text', id: 'acct-name', placeholder: 'How other players see you', maxlength: 24 });
    const confirm = h('input', { type: 'password', id: 'acct-confirm', maxlength: 128, autocomplete: 'new-password' });
    const go_ = async () => {
      S.accountError = '';
      if (password.value !== confirm.value) { S.accountError = 'The passwords do not match.'; return renderAccount(); }
      try {
        await accountAct({ action: 'sign_up', email: S.accountEmail, password: password.value, name: name.value.trim() });
        S.accountView = 'verify';
        renderAccount();
      } catch { /* shown */ }
    };
    confirm.addEventListener('keydown', submitOnEnter(go_));
    body = [h('h1', {}, 'Create your SixM account'), h('p', { class: 'muted' }, 'One account for every SixM server, with a permanent player ID.'), err,
      field('Display name', name), field('Email', email), field('Password', password), field('Repeat password', confirm),
      h('button', { class: 'btn primary large wide-btn', id: 'acct-submit', disabled: busy, onclick: go_ }, busy ? 'Creating…' : 'Create account'),
      h('div', { class: 'auth-alt' }, 'Already have an account? ', h('button', { class: 'link-btn', onclick: () => switchTo('sign_in') }, 'Sign in'))];
  } else if (view === 'verify') {
    body = [h('h1', {}, 'Check your email'),
      h('p', { class: 'muted' }, 'We sent a verification link to ', h('b', {}, S.accountEmail), '. Open it, then sign in here.'), err,
      h('button', { class: 'btn primary large wide-btn', onclick: () => switchTo('sign_in') }, 'Go to sign in'),
      h('div', { class: 'auth-alt' }, 'No email? ', h('button', { class: 'link-btn', onclick: () => quiet(accountAct({ action: 'resend', email: S.accountEmail }, 'Verification email sent')) }, 'Send it again'))];
  } else if (view === 'forgot' || view === 'forgot_sent') {
    const go_ = async () => { S.accountError = ''; try { await accountAct({ action: 'forgot', email: S.accountEmail }); S.accountView = 'forgot_sent'; renderAccount(); } catch { /* shown */ } };
    email.addEventListener('keydown', submitOnEnter(go_));
    body = view === 'forgot_sent'
      ? [h('h1', {}, 'Check your email'), h('p', { class: 'muted' }, 'If ', h('b', {}, S.accountEmail), ' has a SixM account, a link to choose a new password is on its way. It works for one hour.'),
          h('button', { class: 'btn primary large wide-btn', onclick: () => switchTo('sign_in') }, 'Back to sign in')]
      : [h('h1', {}, 'Reset your password'), h('p', { class: 'muted' }, 'Enter your account email and we will send you a link to choose a new password.'), err,
          field('Email', email),
          h('button', { class: 'btn primary large wide-btn', id: 'acct-submit', disabled: busy, onclick: go_ }, busy ? 'Sending…' : 'Send reset link'),
          h('div', { class: 'auth-alt' }, h('button', { class: 'link-btn', onclick: () => switchTo('sign_in') }, 'Back to sign in'))];
  } else {
    const go_ = async () => {
      S.accountError = '';
      try { await accountAct({ action: 'sign_in', email: S.accountEmail, password: password.value }, 'Signed in'); S.accountAdding = null; renderAccount(); } catch { /* shown */ }
    };
    password.addEventListener('keydown', submitOnEnter(go_));
    body = [h('h1', {}, title), h('p', { class: 'muted' }, a.message || 'Your SixM account signs you in to every server that supports it.'), err,
      field('Email', email), field('Password', password),
      h('div', { class: 'auth-row' }, h('button', { class: 'link-btn', onclick: () => switchTo('forgot') }, 'Forgot password?')),
      h('button', { class: 'btn primary large wide-btn', id: 'acct-submit', disabled: busy, onclick: go_ }, busy ? 'Signing in…' : 'Sign in'),
      h('div', { class: 'auth-alt' }, 'New to SixM? ', h('button', { class: 'link-btn', id: 'acct-to-sign-up', onclick: () =>
        a.development ? switchTo('sign_up') : quiet(accountAct({ action: 'open_web', page: 'register' })) }, 'Create an account')),
      h('div', { class: 'auth-alt' }, h('button', { class: 'link-btn quiet-link', onclick: () => switchTo('browser') }, 'Sign in with your browser instead')), back, others];
  }
  fill(page, h('div', { class: 'auth-wrap' }, card(body), a.development ? h('div', { class: 'auth-dev' }, 'Development account service · ' + a.service) : null));
}
async function loadOutbox() {
  try {
    const r = await msix.request('launcher.account_dev', { action: 'outbox', email: S.accountEmail || '' });
    S.outbox = (r.body && r.body.messages) || [];
  } catch (e) { toast(e.message, 'bad'); }
  if (S.page === 'developer') renderDeveloper();
}
function outboxBlock() {
  const list = S.outbox;
  return h('div', { class: 'setting stack' },
    h('div', { class: 's-text' }, h('b', {}, 'Development outbox'), h('small', {}, 'Emails the local account service would have sent' + (S.accountEmail ? ' to ' + S.accountEmail : '') + '. Links open in your browser.')),
    h('div', {}, h('button', { class: 'btn small', onclick: () => quiet(loadOutbox()) }, list ? 'Reload' : 'Show')),
    list ? (list.length ? h('div', { class: 'outbox' }, list.slice(0, 5).map((m) => h('div', { class: 'mail' },
      h('b', {}, m.subject), h('span', { class: 'dim' }, ' · ' + m.recipient + ' · ' + fmtClock(m.created_at)),
      m.link ? h('div', {}, h('button', { class: 'link-btn', onclick: () => quiet(act('launcher.account_dev', { action: 'open', link: m.link })) }, 'Open link')) : null)))
      : h('div', { class: 'dim' }, 'No emails yet.')) : null);
}

// ---- developer ------------------------------------------------------------------------------
async function loadDiag() {
  try { S.diag = await msix.request('launcher.diagnostics'); S.log = S.diag.log; } catch (e) { toast(e.message, 'bad'); }
  if (S.page === 'developer') renderDeveloper();
}
function renderDeveloper() {
  const page = $('#page-developer');
  const st = S.settings, local = S.local, ls = local.stats || {}, d = S.diag, c = S.connection, dir = S.directory;
  const localServer = S.servers.get('local') || {};
  const stat = (l, v) => h('div', {}, h('div', { class: 'l' }, l), h('div', { class: 'v' }, v));
  const adapter = h('select', { id: 'set-adapter', 'aria-label': 'Client adapter' }, h('option', { value: 'marker' }, 'Marker'), h('option', { value: 'limited' }, 'Limited'));
  adapter.value = st.adapter;
  adapter.addEventListener('change', () => saveSetting({ adapter: adapter.value }));
  const log = h('div', { class: 'log', id: 'log', role: 'log' }, S.log.map(logLine));
  const opts = d && d.client_options ? Object.entries(d.client_options).filter(([, v]) => v).map(([k]) => '--' + k).join(' ') : '';
  fill(page, h('div', { class: 'narrow', style: 'max-width:880px' },
    h('div', { class: 'page-head' }, h('h1', {}, 'Developer')),
    S.runtimePackage ? h('section', { class: 'group' }, h('h2', {}, 'Private server'),
      h('p', {}, 'To host freeroam, follow the Private server procedure in START-HERE.md in this package. It provisions the account, TLS and spawn settings for your server.')) :
    h('section', { class: 'group' }, h('h2', {}, 'Local test server'),
      settingRow('sixm-server.exe on this PC', local.running ? 'Running on 127.0.0.1:' + local.port + (local.statistics ? '' : ' · this build reports no statistics') : local.starting ? 'Starting…' : local.available ? 'Stopped' : 'sixm-server.exe not found in the SixM folder',
        local.running || local.starting
          ? h('button', { class: 'btn', onclick: () => quiet(act('launcher.local', { action: 'stop' })) }, 'Stop')
          : h('button', { class: 'btn primary', disabled: !local.available, onclick: () => quiet(act('launcher.local', { action: 'start' })) }, 'Start')),
      local.running ? h('div', { class: 'dev-grid' },
        stat('Players', String(localServer.players ?? ls.clients_playing ?? 0)),
        stat('Uptime', ls.uptime_ms != null ? fmtUptime(Math.floor(ls.uptime_ms / 1000)) : '—'),
        stat('Tick', ls.tick_hz != null ? ls.tick_hz.toFixed(1) + ' Hz' : '—'),
        stat('Connections', ls.connections_total != null ? ls.connections_total + ' / ' + (ls.disconnections_total ?? 0) + ' closed' : String(local.joins ?? 0) + ' joins'),
        stat('Traffic', ls.bytes_sent != null ? fmtBytes(ls.bytes_sent) + ' out' : '—')) : null,
      settingRow('Port and tick rate', null, numberSetting('local_port', 'Port', 1, 65535), numberSetting('local_hz', 'Tick rate', 10, 120)),
      settingRow('Start with the launcher', null, toggle('auto_start_local', 'Start with the launcher'))),
    h('section', { class: 'group' }, h('h2', {}, 'Server directory'),
      settingRow('Directory address', 'A009 sixm-directory. Empty uses http://127.0.0.1:30200 in developer mode.', textSetting('directory_url', 'http://127.0.0.1:30200', 'url-input')),
      settingRow('Viewer token', 'Lists private development servers (sent as a bearer token). Stored in the launcher profile.', textSetting('directory_token', 'not set', 'url-input', 'password')),
      h('div', { class: 'status-line' }, h('i', { class: 'dot ' + (dir.state === 'ok' ? 'good' : dir.state === 'error' ? 'bad' : '') }),
        dir.state === 'ok' ? dir.count + (dir.count === 1 ? ' server' : ' servers') + ' from ' + dir.url + ' at ' + fmtClock(dir.fetched_at) : dir.state === 'error' ? dir.message + ' (' + dir.url + ')' : 'Not read yet'),
      settingRow('Sample listings', 'Invented servers to try the browser with many entries. They cannot be joined.', toggle('show_dev_listings', 'Sample listings'))),
    h('section', { class: 'group' }, h('h2', {}, 'Accounts'),
      settingRow('Account service', 'Packaged launchers use their build’s account issuer. Local development profiles accept a loopback service.', textSetting('account_url', 'http://127.0.0.1:8787', 'url-input')),
      settingRow('Development sign-in', 'Used on gameplay servers when you are not signed in to a SixM account, or the client cannot take an account token yet: synthetic:<name>.',
        textSetting('login', 'synthetic:yourname', 'login-input')),
      S.account.development ? outboxBlock() : null),
    h('section', { class: 'group' }, h('h2', {}, 'Client'),
      settingRow('Adapter', 'sixm-client --adapter', adapter),
      settingRow('Session length (minutes)', 'sixm-client --duration-ms', numberSetting('session_minutes', 'Session length', 1, 60))),
    h('section', { class: 'group' }, h('h2', {}, 'Diagnostics'),
      d ? h('dl', { class: 'kv' },
        h('dt', {}, 'Launcher'), h('dd', {}, d.launcher_version + ' · ' + d.engine + ' ' + d.engine_version),
        h('dt', {}, 'Client'), h('dd', { class: 'mono' }, d.client.path + (d.client.exists ? '' : ' (missing)')),
        h('dt', {}, 'Client options'), h('dd', {}, opts || 'not probed yet'),
        h('dt', {}, 'Server'), h('dd', { class: 'mono' }, d.server.path + (d.server.exists ? '' : ' (missing)')),
        h('dt', {}, 'Processes'), h('dd', {}, 'client ' + (d.client_pid ?? '—') + ' · server ' + (d.server_pid ?? '—')),
        h('dt', {}, 'Connection'), h('dd', {}, c.state + (c.session ? ' · session ' + c.session + ' / entity ' + c.entity : '') + (c.join_ms ? ' · joined in ' + c.join_ms + ' ms' : '')),
        h('dt', {}, 'Profile'), h('dd', { class: 'mono' }, d.profile)) : h('div', { class: 'dim' }, 'Loading…'),
      h('div', { style: 'display:flex;gap:8px;margin-top:4px' },
        h('button', { class: 'btn small', onclick: () => quiet(act('launcher.copy_text', { text: S.log.map((l) => fmtClock(l.at) + ' ' + l.source + ' ' + l.text).join('\n') }, 'Log copied')) }, 'Copy log'),
        h('button', { class: 'btn small quiet', onclick: () => quiet(act('launcher.open_folder', { which: 'sixm' })) }, 'Open SixM folder'),
        h('button', { class: 'btn small quiet', onclick: () => quiet(act('launcher.open_folder', { which: 'profile' })) }, 'Open profile')),
      log)));
  log.scrollTop = log.scrollHeight;
}
function logLine(l) {
  return h('div', {}, h('span', { class: 't' }, fmtClock(l.at)), h('span', { class: 'src ' + l.source }, l.source), l.text);
}

// ---- render and events ----------------------------------------------------------------------
function render() {
  renderSession();
  renderAccountNav();
  if (S.page === 'home') renderHome();
  else if (S.page === 'servers') { if (!$('#page-servers').contains($('#search'))) renderServers(); else renderServerRows(); }
  else if (S.page === 'favourites') renderFavourites();
  else if (S.page === 'hosting') renderHosting();
  else if (S.page === 'installations') renderInstallations();
  else if (S.page === 'graphics') renderGraphics();
  else if (S.page === 'mods') renderMods();
  else if (S.page === 'performance') renderPerformance();
  else if (S.page === 'diagnostics') renderDiagnostics();
  else if (S.page === 'settings') renderSettings();
  else if (S.page === 'controls') renderControls();
  else if (S.page === 'developer') renderDeveloper();
  else if (S.page === 'account') renderAccount();
  else if (S.page === 'character') {
    try {
      if (typeof renderCharacter !== 'function') throw new Error('Missing character editor');
      renderCharacter();
    } catch {
      fill($('#page-character'), h('div', { class: 'group', role: 'alert' },
        h('b', {}, 'Character editor unavailable'),
        h('p', {}, 'Update SixM, then try again. You can also edit your look in game with F8 → Online → Character → Edit Appearance.'),
        h('button', { class: 'btn', id: 'cc-open-retry', onclick: () => render() }, 'Try again'),
        S.canRepair ? repairButton() : null));
    }
  }
  renderDetails();
}
// Light refresh: keep focus and typing in the search box intact.
function refreshLists() {
  renderSession();
  if (S.page === 'servers') renderServerRows();
  else if (S.page === 'home' || (S.page === 'favourites' && S.savedTab !== 'direct')) render();
  renderDetails();
}
msix.on('launcher.server', (s) => {
  S.servers.set(s.id, s);
  if (!S.order.includes(s.id)) S.order.push(s.id);
  refreshLists();
});
let navigationReady = false;
async function presentOfficialLink() {
  if (!navigationReady || !await msix.request('launcher.official_selection', {})) return false;
  const server = S.servers.get('sixm-official-online');
  if (!server || server.source !== 'official' || !server.pinned) return false;
  go('servers');
  openDetails(server.id);
  await msix.request('launcher.official_presented', {});
  return true;
}
msix.on('launcher.official_link', () => quiet(presentOfficialLink()));
// Update ready: the update agent downloaded a signed SixM update. The same state as the tray item "Restart to update"
// and the Windows notification; Restart does what that item does (with a game, join or Prepare running it asks first).
// The close button hides it until the launcher restarts, or until a newer update is ready.
S.update = { show: false };
function renderUpdateBanner() {
  const u = S.update || {}, el = $('#update-banner');
  // 0.2.47: a newer SixM exists and does not arrive by itself. Never hidden for longer than this page.
  if (!u.show && u.trouble) {
    const t = u.trouble, why = tr('update.trouble.' + (('update.trouble.' + t.problem) in TEXT.en ? t.problem : 'unknown'));
    const text = t.version ? tr('update.trouble', { version: t.version, why }) : tr('update.trouble.days', { why });
    el.hidden = S.updateTroubleHidden === t.version + t.problem;
    $('#main').classList.toggle('has-update', !el.hidden);
    if (el.hidden) return void el.replaceChildren();
    el.lang = tr.language;
    return void fill(el,
      h('i', { class: 'dot', 'aria-hidden': 'true' }),
      h('span', { class: 'ub-text two', id: 'update-text', title: text }, text),
      h('button', { class: 'btn primary small', id: 'update-get', onclick: () => quiet(act('launcher.open_download', {})) }, tr('update.get')),
      h('button', { class: 'btn quiet small ub-close', id: 'update-hide', title: tr('update.hide'), 'aria-label': tr('update.hide.label'), html: ICON.close,
        onclick: () => { S.updateTroubleHidden = t.version + t.problem; renderUpdateBanner(); } }));
  }
  let dismissed = '';
  try { dismissed = sessionStorage.getItem('sixm-update-dismissed') || ''; } catch { /* storage off: never hidden */ }
  const shown = !!u.show && dismissed !== u.version;
  el.hidden = !shown;
  $('#main').classList.toggle('has-update', shown);
  if (!shown) return void el.replaceChildren();
  el.lang = tr.language;
  const message = tr.said(u.message);
  fill(el,
    h('i', { class: 'dot', 'aria-hidden': 'true' }),
    h('span', { class: 'ub-text', id: 'update-text', title: message }, message),
    h('button', { class: 'btn primary small', id: 'update-restart', onclick: () => quiet(act('launcher.restart_to_update', {})) }, tr(u.deferred ? 'update.restart.now' : 'update.restart')),
    h('button', { class: 'btn quiet small ub-close', id: 'update-hide', title: tr('update.hide'), 'aria-label': tr('update.hide.label'), html: ICON.close,
      onclick: () => { try { sessionStorage.setItem('sixm-update-dismissed', u.version); } catch { /* hidden for this page only */ } S.update = { ...u, show: false }; renderUpdateBanner(); } }));
}
msix.on('launcher.update', (u) => { S.update = u; renderUpdateBanner(); const row = $('#update-state'); if (row) fill(row, updateState()); });
// "Update required" (a server refused this SixM as too old): restart into the update even when none is downloaded
// yet; the update agent installs it, or fetches it as SixM starts again. A launcher not installed by SixM Setup cannot.
async function restartForUpdate() {
  const restarting = await act('launcher.restart_to_update', { required: true });
  if (!restarting) toast(tr('play.update.by_hand'), 'bad');
}
msix.on('launcher.servers', () => quiet(reload()));
// A step of the launcher failed (Windows low on memory, for example) and the launcher kept running (Backend::fault).
msix.on('launcher.fault', (f) => toast(f.message, 'bad'));
msix.on('launcher.mods_scan', (r) => { toast(r.scan, r.code === 2 ? 'bad' : ''); quiet(loadMods(S.mods && S.mods.install)); });
// B008: changes made on the website (name, avatar, signing this launcher out) show when the
// launcher comes back to the front; the backend also re-checks every 2 minutes.
const recheckAccount = () => { if (S.account.state === 'signed_in' && !document.hidden) quiet(msix.request('launcher.account', { action: 'refresh', since: 30 })); };
window.addEventListener('focus', recheckAccount);
document.addEventListener('visibilitychange', recheckAccount);
msix.on('launcher.account', (a) => {
  const newlyReady = a.state === 'signed_in' && a.verified && !a.needs_public_username &&
    (S.account.state !== 'signed_in' || !S.account.verified || S.account.needs_public_username);
  const changed = (a.player_id || '') !== (S.account.player_id || '');
  if (S.accountAdding && a.state === 'signed_in' && S.account.browser && !a.browser) S.accountAdding = null; // the browser finished
  if (changed && a.player_id) { // 0.2.41 Switch account: nothing from the previous account stays in the page
    S.accountAdding = null; S.accountEmail = ''; S.accountError = '';
  }
  // The look is swapped when the service confirms the account (signed_in), not when the switch starts.
  if (a.state === 'signed_in' && a.player_id !== S.lookFor) {
    S.lookFor = a.player_id;
    if (typeof ccReload === 'function') ccReload();
  }
  const problem = (a.problem || {}).id !== (S.account.problem || {}).id;
  if (S.account.problem && !a.problem) S.accountError = ''; // the service answered: its old error goes too
  S.account = a; renderAccountNav(); if (S.page === 'account') renderAccount();
  if (problem && S.page === 'home') renderHome();
  if (newlyReady) quiet(firstRun());
});
msix.on('launcher.installation', (state) => {
  const finished = S.install.setting_up && !state.setting_up;
  const waited = checking(activeInstall());
  for (const p of state.profiles || []) { // what "Check" found out about the original folder stays while nothing changed
    const old = S.install.profiles.find((x) => x.id === p.id && x.host_dir === p.host_dir && x.version === p.version);
    if (old && old.sourceVersion !== undefined) p.sourceVersion = old.sourceVersion, p.sourceNewer = old.sourceNewer;
  }
  S.install = state;
  if (finished && !state.setup_error) {
    S.setupArchives.delete(state.setup_id);
    toast(state.setup_result || 'Installation prepared. Choose a server to join.', 'good');
  }
  if (['installations', 'home', 'settings'].includes(S.page) || waited !== checking(activeInstall())) render(); // Join is on every page
});
msix.on('launcher.performance', (p) => {
  S.perf = p;
  if (S.page === 'performance') renderPerformance();
  else if (S.page === 'home' && busy()) renderSessionMetrics();
});
msix.on('launcher.connection', (c) => {
  const before = S.connection.state;
  S.connection = c;
  if (before !== c.state) {
    watchPerformance(S.page === 'performance' || (S.page === 'home' && busy()));
    if (c.state === 'connected') toast(tr('play.joined.toast', { server: c.server_name, ms: c.join_ms }), 'good');
    if (c.state === 'failed') toast(c.last_error || tr('play.not_joined'), 'bad');
    render();
  } else {
    refreshLists();
  }
});
msix.on('launcher.local', (l) => { S.local = l; if (S.page === 'developer') renderDeveloper(); refreshLists(); });
msix.on('launcher.log', (l) => {
  S.log.push(l);
  if (S.log.length > 400) S.log.shift();
  const log = $('#log');
  if (log && S.page === 'developer') {
    const stick = log.scrollHeight - log.scrollTop - log.clientHeight < 40;
    log.append(logLine(l));
    if (stick) log.scrollTop = log.scrollHeight;
  }
});
document.addEventListener('keydown', (e) => {
  if (e.key === 'Escape' && S.selected) { closeDetails(); e.preventDefault(); }
  if ((e.ctrlKey && e.key.toLowerCase() === 'f') || (e.key === '/' && !['INPUT', 'SELECT'].includes(document.activeElement.tagName))) {
    e.preventDefault();
    if (S.page !== 'servers') go('servers');
    setTimeout(() => $('#search') && $('#search').focus(), 0);
  }
  if (e.key === 'Enter' && S.selected && document.activeElement === document.body) quiet(join(S.selected));
});

// ---- start ----------------------------------------------------------------------------------
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const until = async (pred, ms = 15000, what = 'condition') => {
  const t0 = performance.now();
  while (!pred()) { if (performance.now() - t0 > ms) throw new Error('timed out waiting for ' + what); await wait(50); }
};
(async () => {
  await reload();
  const p = params.get('page');
  go(['home', 'servers', 'favourites', 'hosting', 'character', 'installations', 'graphics', 'controls', 'mods', 'performance', 'diagnostics', 'account', 'settings', 'developer'].includes(p) ? p : p === 'details' ? 'servers' : 'home');
  navigationReady = true;
  quiet(msix.request('launcher.update_state', {}).then((u) => { S.update = u; renderUpdateBanner(); }));
  quiet(msix.request('launcher.refresh'));
  if (!await presentOfficialLink()) quiet(firstRun());
  quiet(msix.request('launcher.hardware', {}).then(() => loadInstall())); // B011: local only, once
  if (SELFTEST) return selftest();
  if (params.has('page') || params.has('scenario')) return capture();
})();

// Screenshot scenarios: the launcher captures the window when the page says it is ready.
async function capture() {
  try {
    const scenario = params.get('scenario');
    if (scenario === 'public-directory') {
      await msix.request('launcher.refresh');
      await until(() => ['ok','error'].includes(S.directory.state), 18000, 'public directory').catch(() => {});
      await reload();
      const listings = all().map(s => ({id:s.id,official:!!sourceTag(s)?.classList.contains('official'),pinned:s.pinned,
        address:s.source === 'official' ? s.address : undefined}));
      await msix.request('launcher.trace',{detail:JSON.stringify({catalogue:listings.slice(0,6),last:S.lastServer,
        directory:S.directory.url,state:S.directory.state})});
    } else if (scenario === 'connected') {
      // Developer: play on the SixM test server this launcher runs.
      await msix.request('launcher.settings', { developer_mode: true });
      await act('launcher.local', { action: 'start' });
      await until(() => S.local.running, 10000, 'test server');
      await reload();
      await join('local');
      await until(() => S.connection.state === 'connected', 15000, 'connection');
      await wait(1500);
      await reload();
      if (params.get('page') === 'details') { go('servers'); openDetails('local'); } else if (params.get('page')) go(params.get('page'));
    } else if (scenario === 'player') {
      // Player: join the most popular server the directory lists (A009).
      await until(() => S.directory.state === 'ok' && all().some((s) => s.source === 'directory' && s.reach === 'online'), 15000, 'directory');
      const t = all().filter((s) => s.source === 'directory' && s.reach === 'online').sort((a, b) => (b.players ?? 0) - (a.players ?? 0))[0];
      await join(t.id);
      await until(() => S.connection.state === 'connected', 15000, 'connection');
      await wait(1500);
      await act('launcher.refresh');
      await wait(2500);
      if (params.get('page') === 'details') { go('servers'); openDetails(t.id); }
    } else if (scenario === 'sign_up' || scenario === 'verify' || scenario === 'forgot') {
      S.accountView = scenario;
      if (scenario === 'verify') S.accountEmail = 'alex@example.test';
      go('account');
    } else if (scenario === 'account_join') {
      // B008 + A011: sign in through the browser, then join the local test server with the SixM
      // account over TLS (its key trusted on first use). Needs a profile whose SixM folder has a
      // data\gameplay.toml with authentication = "sixm+synthetic" and this account service.
      await until(() => S.account.state !== 'checking', 5000, 'account').catch(() => {});
      if (S.account.state !== 'signed_in') {
        go('account');
        await msix.request('launcher.account', { action: 'browser_sign_in' });
        await until(() => S.account.state === 'signed_in', 25000, 'browser sign-in');
      }
      await act('launcher.local', { action: 'start' });
      await until(() => S.local.running, 15000, 'test server');
      await reload();
      await wait(1500);
      // page=addr: the same server added by address. Its own claim of a server_id is not trusted,
      // so the token names the address (audit B008-1); a server without that public address refuses it.
      let target = 'local';
      if (params.get('page') === 'addr') {
        const added = await act('launcher.add_server', { name: 'Added by address', host: '127.0.0.1', port: S.local.port || 30199 });
        target = added.id;
        await act('launcher.query', { id: target });
        await wait(2500);
        await reload();
      }
      await join(target);
      await until(() => S.connection.state === 'connected' || S.connection.state === 'failed', 20000, 'connection');
      if (S.connection.pin_changed === 'local' && params.get('page') === 'trust') { // the player accepts the new key
        await act('launcher.trust_pin', { id: 'local' });
        await join('local');
        await until(() => S.connection.state === 'connected' || S.connection.state === 'failed', 20000, 'connection');
      }
      await wait(1500);
      await reload();
      const c = S.connection, s = S.servers.get(target);
      quiet(msix.request('launcher.trace', { detail: 'join: ' + c.state + ' | login: ' + c.login + ' | error: ' + c.last_error + ' | auth ' + s.auth + ', tls ' + s.tls + ', pinned ' + s.pinned + ', accounts ' + s.accounts }));
      go('servers'); openDetails(target);
    } else if (scenario === 'browser_sign_in') {
      // B008: sign in through the browser (in tests SIXM_LAUNCHER_BROWSER drives a headless one),
      // then show a player's view of the profile.
      await msix.request('launcher.settings', { developer_mode: true });
      await reload();
      go('account');
      await msix.request('launcher.account', { action: 'browser_sign_in' });
      await until(() => S.account.state === 'signed_in', 55000, 'browser sign-in');
      // A player's view: the account service set explicitly, developer mode off.
      await msix.request('launcher.settings', { account_url: S.account.service, developer_mode: false });
      await reload();
      go(params.get('page') || 'account');
      await wait(1500);
    } else if (scenario === 'signed_in') {
      // A fresh account through the local account service: sign up, verify by the development
      // outbox link, sign in; then leave developer mode so the screenshot shows a player's view.
      await msix.request('launcher.settings', { developer_mode: true });
      const email = 'alex-' + Math.random().toString(36).slice(2, 7) + '@example.test', password = 'screenshot-password-1';
      await msix.request('launcher.account', { action: 'sign_up', email, password, name: 'Alex Rivera' });
      const box = await msix.request('launcher.account_dev', { action: 'outbox', email });
      await msix.request('launcher.account_dev', { action: 'follow', link: box.body.messages[0].link });
      await msix.request('launcher.account', { action: 'sign_in', email, password });
      await msix.request('launcher.settings', { developer_mode: false });
      await reload();
      go(params.get('page') || 'account');
      await wait(1500);
    } else if (/^menu-(everyone|roles|off)$/.test(scenario || '')) {
      // Host a Server > Configure: the Mod menu card in each mode, on a sample world (nothing is saved).
      go('hosting');
      await until(() => !worldUI.pending, 8000, 'worlds').catch(() => {});
      const mode = scenario.slice(5);
      const menu = mode === 'roles' ? { mode, roles: ['admin', 'moderator', 'event_staff'], features: { god_mode: { rule: 'roles', roles: ['admin'] },
        never_wanted: { rule: 'deny' }, noclip: { rule: 'roles', roles: ['admin', 'moderator'] }, spectate: { rule: 'roles', roles: ['admin'] } } }
        : mode === 'off' ? { mode, features: { never_wanted: { rule: 'deny' }, spectate: { rule: 'deny' } } } : { mode };
      worldUI.error = '';
      worldUI.editing = { id: '0'.repeat(32), name: 'Friday freeroam', description: 'Cars and races, staff on hand.', maxPlayers: 16, port: 30122,
        template: 'online', network: 'lan', persistent: true, menu };
      renderHosting();
      await wait(100);
      $('#menu-card').scrollIntoView({ block: 'start' });
    } else if (params.get('page') === 'details') {
      const first = filtered()[0];
      if (first) openDetails(first.id);
    }
    if (params.get('page') === 'developer') await loadDiag();
    // B011 pages: let graphics load and a minute's worth of telemetry gather a few samples.
    if (params.get('page') === 'graphics') await until(() => $('#gfx-apply'), 8000, 'graphics').catch(() => {});
    if (params.get('page') === 'performance') await until(() => S.perf && S.perf.history.length >= 8, 15000, 'samples').catch(() => {});
    if (params.get('scenario') === 'validate' && S.install.active) { S.instSel = S.install.active; await validateInstall(S.install.active); }
    // Let the status queries (A009 info/status round trips) answer before the capture.
    await until(() => !all().some((s) => s.reach === 'checking'), 6000, 'status').catch(() => {});
    await wait(700);
  } catch (e) {
    console.warn(e);
  }
  await msix.request('launcher.capture_ready');
}

// End-to-end self-test of the main flows against the real SixM programs.
async function selftest() {
  const steps = [];
  const step = (s) => { steps.push(s); quiet(msix.request('launcher.trace', { detail: s })); };
  const expect = (c, m) => { if (!c) throw new Error('expected: ' + m); };
  const expectReject = async (p, code) => { try { await p; } catch (e) { if (e.code === code) return e; throw new Error('expected ' + code + ', got ' + e.code + ': ' + e.message); } throw new Error('expected rejection ' + code); };
  const set = async (patch) => { apply(await msix.request('launcher.settings', patch)); render(); };
  try {
    if (params.get('scenario') === 'local-browser-callback') {
      await set({ developer_mode: true, account_url: 'http://127.0.0.1:8787' });
      expect(S.account.development && S.account.browser_test, 'isolated loopback account service and test browser');
      await msix.request('launcher.account', { action: 'browser_sign_in' });
      await until(() => S.account.state === 'signed_in' && S.account.verified, 30000, 'verified browser handoff');
      await msix.request('launcher.account', { action: 'sign_out' });
      return msix.request('launcher.selftest_result', { ok: true, detail: 'loopback browser callback, PKCE exchange and verified account' });
    }
    if (params.get('scenario') === 'production-offline') {
      expect(S.account.service && S.account.service === S.service.accounts, 'production issuer');
      go('account');
      await until(() => $('#account-error')?.textContent === 'Accounts aren’t open yet.', 30000, 'offline accounts notice');
      await expectReject(msix.request('launcher.account', { action: 'browser_sign_in' }), 'accounts_closed');
      expect(!S.account.browser, 'no callback listener started while offline');
      return msix.request('launcher.selftest_result', { ok: true, detail: 'production issuer and offline sign-in notice' });
    }
    if (params.get('scenario') === 'production-links') {
      expect(S.account.service && S.account.service === S.service.accounts, 'production account issuer');
      go('account');
      const links = await msix.request('launcher.account', { action: 'check_browser' });
      expect(new URL(links.register).origin === S.service.website, 'public registration');
      $('#acct-register-web').click();
      $('#acct-browser').click();
      await until(() => S.account.browser || !!S.accountError, 20000, 'browser handoff');
      expect(S.account.browser, S.accountError || 'browser started');
      const request = new URL(S.account.browser_url);
      expect(request.origin === S.service.website && request.pathname === new URL(links.website).pathname &&
        request.searchParams.has('port') && request.searchParams.has('state') && request.searchParams.has('code_challenge'), 'discovered sign-in with callback and PKCE');
      await msix.request('launcher.account', { action: 'browser_cancel' });
      return msix.request('launcher.selftest_result', { ok: true, detail: 'production discovery and browser actions' });
    }
    if (params.get('scenario') === 'installed-larp') {
      go('installations');
      await loadInstall();
      const p = S.install.profiles.find(x => x.id === S.install.active);
      expect(p && p.host_dir && p.game_dir && S.setupArchives.get(p.id), 'real host, game and release archive discovered');
      expect(p.host_report.state === 'found' && p.game_report.state === 'found' && p.game_report.executable_present, 'host and game executables present');
      await detectInstall(p, true);
      const again = S.install.profiles.find(x => x.id === p.id);
      expect(again.host_dir === p.host_dir && again.game_dir === p.game_dir, 'repeat detection preserves selections');
      const web = await msix.request('launcher.account', { action: 'check_browser' });
      expect(web.website === S.service.website_staging + '/launcher/sign-in/' && web.issuer === S.service.accounts_staging && web.issuer === S.account.service, 'HTTPS sign-in discovery for the configured issuer');
      return msix.request('launcher.selftest_result', { ok: true, detail: [again.host_dir, again.game_dir, S.setupArchives.get(p.id), web.website].join(' | ') });
    }
    if (params.get('scenario') === 'migration') {
      // A profile from the previous launcher (no B011 fields) and a graphics.json this launcher must not overwrite.
      const st = await msix.request('launcher.install', { action: 'state' });
      const old = st.profiles.find((x) => x.id === 'install-7');
      expect(old && old.name === 'Old Larp' && old.graphics_preset === 'host-default' && old.graphics_overrides === 0 && old.last_launch === 0, 'old installation loaded with defaults');
      expect(S.servers.get('custom-3') && S.servers.get('custom-3').favourite, 'servers and favourites kept');
      let g = await msix.request('launcher.graphics', { action: 'state', install: 'install-7' });
      expect(g.store.read_only && g.store.load_error, 'unreadable or newer graphics.json detected: ' + g.store.load_error);
      await expectReject(msix.request('launcher.graphics', { action: 'save', install: 'install-7', scope: 'host', values: { reflex: 'on' } }), 'read_only');
      await expectReject(msix.request('launcher.graphics', { action: 'preset_create', name: 'x' }), 'read_only');
      g = await msix.request('launcher.graphics', { action: 'save', install: 'install-7', scope: 'install', values: { reflex: 'on' } });
      expect(g.overrides.reflex === 'on', 'installation preferences still saved in launcher.json');
      const created = await msix.request('launcher.install', { action: 'create', name: 'New', host: 'larp' });
      expect(created.active === 'install-8', 'new ids continue after the old ones (' + created.active + ')');
      if (/not valid JSON/.test(g.store.load_error)) {
        g = await msix.request('launcher.graphics', { action: 'reset_store' });
        expect(!g.store.read_only, 'malformed graphics.json moved aside and preferences reset');
      }
      return msix.request('launcher.selftest_result', { ok: true, detail: 'migration: ' + g.store.load_error });
    }
    // The choices asked once, over a restart (tests/Test-B011Migration.ps1 runs these two after each other on one profile).
    if (['choices-set', 'choices-kept'].includes(params.get('scenario'))) {
      const digest = 'a'.repeat(64);
      const offer = () => Object.assign(S.servers.get('custom-3'), { stream: { digest, files: 3, bytes: 1000, required_bytes: 10, sounds: 1, textures: 2, models: 0 } });
      if (params.get('scenario') === 'choices-set') {
        expect(S.settings.stream_never === false && S.settings.save_notice_seen === false && !S.servers.get('custom-3').stream_answer, 'an old profile: everything is asked');
        go('home');
        expect($('#save-notice'), 'the save note is shown');
        $('#save-notice button').click();
        await until(() => !$('#save-notice'), 5000, 'the save note dismissed');
        const asked = streamChoice(offer());
        expect($('#stream-choice'), 'the content question is asked');
        $('#stream-required').click();
        expect(await asked === 'required', 'the answer counts');
        const kept = (await msix.request('launcher.state')).servers.find((x) => x.id === 'custom-3').stream_answer;
        expect(kept && kept.answer === 'required' && kept.approval === StreamConsent.approval(offer().stream), 'the launcher keeps the answer');
        go('settings');
        $('#set-stream_never').click();
        await until(() => S.settings.stream_never, 5000, 'never download');
      } else {
        expect(S.settings.stream_never === true, '"never download" is still set');
        expect(await streamChoice(Object.assign({}, offer(), { stream: { ...offer().stream, required_bytes: 0 } })) === 'none' && !$('#stream-choice'), 'nothing is asked and nothing downloaded');
        go('home');
        expect(!$('#save-notice'), 'the save note stays dismissed');
        go('settings');
        expect($('#set-stream_never').checked, 'Settings shows it');
        await saveSetting({ stream_never: false });
        expect(await streamChoice(offer()) === 'required' && !$('#stream-choice'), 'the answer for this server is still known');
      }
      return msix.request('launcher.selftest_result', { ok: true, detail: params.get('scenario') });
    }
    if (params.get('scenario') === 'b011') {
      await b011Selftest(step, expect, expectReject);
      return msix.request('launcher.selftest_result', { ok: true, detail: steps.join(', ') });
    }
    if (params.get('scenario') === 'c017') {
      await c017Selftest(step, expect, expectReject);
      return msix.request('launcher.selftest_result', { ok: true, detail: steps.join(', ') });
    }
    if (params.get('scenario') === 'host-profiles') {
      await installSelftest(step, expect, expectReject);
      return msix.request('launcher.selftest_result', { ok: true, detail: steps.join(', ') });
    }
    if (params.get('scenario') === 'runtime-package') {
      expect(S.runtimePackage && S.clientAvailable, 'all installed runtime hashes match the launcher');
      const server = await msix.request('launcher.add_server', { host: '127.0.0.1', port: 1 });
      await expectReject(msix.request('launcher.connect', { id: server.id }), 'unsupported_host');
      await msix.request('launcher.selftest_result', { ok: true, detail: 'packaged runtime verified; Join requires a selected installation' });
      return;
    }
    if (params.get('scenario') === 'runtime-missing-marker') {
      await expectReject(msix.request('launcher.connect', { id: 'custom-1' }), 'setup_required');
      await msix.request('launcher.selftest_result', { ok: true, detail: 'managed path with missing setup marker refused' });
      return;
    }
    if (params.get('scenario') === 'runtime-onboarding-persist') {
      const install = await msix.request('launcher.install', { action: 'state' });
      const p = install.profiles.find((item) => item.id === install.active);
      expect(p.prepared && /hosts[\\/]install-1[\\/]Larp$/i.test(p.host_dir), 'staged installation persisted');
      await expectReject(msix.request('launcher.connect', { id: 'custom-1' }), 'sign_in');
      await msix.request('launcher.selftest_result', { ok: true, detail: 'restart reuses prepared profile' });
      return;
    }
    if (params.get('scenario') === 'runtime-onboarding') {
      openDetails('custom-1');
      $('#detail-join').click();
      await until(() => S.page === 'installations' && $('#prepare-host'), 10000, 'first Join opens setup');
      const p = S.install.profiles.find((item) => item.id === S.install.active);
      $('#setup-archive').value = p.host_dir + '/bad.zip';
      $('#prepare-host').click();
      await until(() => S.install.setup_error.includes('Fixture archive'), 12000, 'setup failure shown');
      expect(!S.install.profiles[0].prepared, 'failed setup preserved original profile');
      $('#setup-archive').value = p.host_dir + '/good.zip';
      $('#prepare-host').click();
      await until(() => S.install.profiles[0].prepared, 12000, 'successful setup');
      await expectReject(msix.request('launcher.connect', { id: 'custom-1' }), 'sign_in');
      await msix.request('launcher.selftest_result', { ok: true, detail: 'first Join, failed archive, retry, prepared profile and account gate' });
      return;
    }
    if (params.get('scenario') === 'runtime-account') {
      const request = () => msix.request('launcher.connect', { id: 'custom-1' });
      await expectReject(request(), 'setup_required');
      await expectReject(msix.request('launcher.settings', { account_url: 'http://example.test' }), 'invalid_url');
      const installs = await msix.request('launcher.install', { action: 'state' });
      const profile = installs.profiles.find((item) => item.id === installs.active);
      const update = (patch) => msix.request('launcher.install', { action: 'update', id: profile.id, ...patch });
      await update({ game_dir: '' });
      await expectReject(request(), 'game_missing');
      await update({ game_dir: profile.game_dir, host_dir: '' });
      await expectReject(request(), 'host_missing');
      await update({ host_dir: profile.host_dir, host: 'custom' });
      await expectReject(request(), 'unsupported_host');
      await update({ host: 'larp' });
      await msix.request('launcher.selftest_result', { ok: true, detail: 'account admission and installation failures' });
      return;
    }
    if (params.get('scenario') === 'runtime-integrity') {
      expect(S.runtimePackage && !S.clientAvailable, 'modified runtime disabled before status probes');
      await expectReject(msix.request('launcher.connect', { id: 'custom-1' }), 'runtime_mismatch');
      await msix.request('launcher.selftest_result', { ok: true, detail: 'modified runtime refused before launch' });
      return;
    }
    if (params.get('scenario') === 'runtime-controller') {
      const row = S.servers.get('custom-1');
      expect(S.runtimePackage && row && S.clientAvailable, 'development package and fixture server');
      for (let attempt = 0; attempt < 2; attempt++) {
        openDetails(row.id);
        $('#detail-join').click();
        await until(() => S.connection.state === 'connected', 12000, 'controller reported spawn');
        await leave();
        await until(() => S.connection.state === 'idle', 12000, 'controller cleaned up');
      }
      const pending = await act('launcher.add_server', { host: '127.0.0.1', port: 2 });
      await reload();
      await join(pending.id);
      await until(() => S.connection.detail === 'Waiting for fixture runtime', 12000, 'runtime wait');
      await leave();
      await until(() => S.connection.state === 'idle', 12000, 'cancellation during startup');
      const premature = await act('launcher.add_server', { host: '127.0.0.1', port: 3 });
      await reload();
      await join(premature.id);
      await until(() => S.connection.state === 'failed', 12000, 'unarmed account request refused');
      expect(S.connection.last_error.includes('verified server'), 'unexpected account request uses no credentials');
      await until(() => !S.connection.child_running, 12000, 'rejected controller exited');
      const refused = await act('launcher.add_server', { host: '127.0.0.1', port: 1 });
      await reload();
      await join(refused.id);
      await until(() => S.connection.state === 'failed', 12000, 'controller crash reported');
      expect(S.connection.last_error.includes('Fixture'), 'actionable controller failure');
      await msix.request('launcher.selftest_result', { ok: true, detail: 'Join button, spawn, disconnect, reconnect and controller failure' });
      return;
    }
    // A player's launcher: no test server, no sample listings, no Developer page.
    expect(!S.servers.has('local') && !all().some((s) => s.source === 'dev'), 'no developer entries for players (' + S.order.join(' ') + ', dev ' + dev() + ')');
    expect($('#nav-developer').hidden, 'Developer page hidden');
    await expectReject(msix.request('launcher.local', { action: 'start' }), 'developer_mode_off');
    step('player view');
    // Settings validation.
    await expectReject(msix.request('launcher.settings', { sixm_root: 'C:\\Windows' }), 'invalid_folder');
    await expectReject(msix.request('launcher.settings', { directory_url: 'ftp://example.org' }), 'invalid_url');
    await expectReject(msix.request('launcher.settings', { login: 'bad login"' }), 'invalid_login');
    await expectReject(msix.request('launcher.settings', { directory_token: 'short' }), 'invalid_token');
    await set({ login: 'synthetic:selftest', refresh_seconds: 60 });
    expect(S.settings.login === 'synthetic:selftest' && S.settings.refresh_seconds === 60, 'settings saved');
    await set({ login: '' });
    // Play reports: on by default, with an off switch on the Settings page.
    expect(S.settings.play_reports === true, 'play reports on by default');
    const pageBefore = S.page;
    go('settings');
    expect(!!$('#set-play_reports') && $('#page-settings').textContent.includes('Play reports'), 'play reports switch shown');
    await set({ play_reports: false });
    expect(S.settings.play_reports === false, 'play reports can be turned off');
    await set({ play_reports: true });
    // Discord status: on by default, with an off switch beside Play reports.
    expect(S.settings.discord_presence === true, 'Discord status on by default');
    expect(!!$('#set-discord_presence') && $('#page-settings').textContent.includes('Discord status'), 'Discord status switch shown');
    await set({ discord_presence: false });
    expect(S.settings.discord_presence === false, 'Discord status can be turned off');
    await set({ discord_presence: true });
    // The Online tab in the game's map: on by default, with an off switch under Game.
    expect(S.settings.map_tab === true, 'Online map tab on by default');
    expect(!!$('#set-map_tab') && $('#page-settings').textContent.includes('Online tab on the map'), 'Online map tab switch shown');
    await set({ map_tab: false });
    expect(S.settings.map_tab === false && (await msix.request('launcher.state')).settings.map_tab === false, 'Online map tab can be turned off');
    await set({ map_tab: true });
    // Language: English unless chosen, kept by the launcher (launcher.json), shown at once.
    expect(tr.language === 'en' && $('#set-language').value === 'en', 'English by default');
    await set({ language: 'es' });
    expect(tr.language === 'es' && $('#set-language').value === 'es' && (await msix.request('launcher.state')).settings.language === 'es', 'language kept');
    renderAccount(); // without opening the page, which would ask the account service
    expect($('#page-account').lang === 'es' && $('#page-account').getAttribute('aria-label') === 'Cuenta', 'Account page in Spanish');
    expect($('#nav button[data-page="home"]').title === 'Jugar' && $('#nav button[data-page="home"] span').textContent === 'Jugar', 'navigation in Spanish');
    await set({ language: '' });
    expect(tr.language === 'en' && $('#nav button[data-page="home"] span').textContent === 'Play', 'back to English');
    // 0.2.43 Character tip: shown on the first open of the page, closed by Got it, gone after "Don't show this again".
    expect(S.settings.creator_tip === true, 'Character tip on by default');
    go('character');
    expect(!!$('#cc-tip') && $('#cc-tip').textContent.includes('F8') && $('#cc-tip').textContent.includes('Edit Appearance'), 'Character tip shown on first open');
    expect(document.activeElement === $('#cc-tip-ok') || !!$('#cc-tip-ok'), 'Character tip has Got it');
    $('#cc-tip-ok').click();
    expect(!$('#cc-tip') && S.settings.creator_tip !== false, 'Got it dismisses once');
    go('settings'); CC.tipShown = false; go('character');
    $('#cc-tip-never').click();
    expect(!$('#cc-tip'), 'Character tip closes');
    await until(() => S.settings.creator_tip === false, 5000, 'creator_tip saved');
    go('settings'); CC.tipShown = false; go('character');
    expect(!$('#cc-tip'), 'Character tip not shown after Don\u2019t show this again');
    await set({ creator_tip: true });
    go('settings'); CC.tipShown = false; go('character');
    document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true }));
    expect(!$('#cc-tip') && S.settings.creator_tip === true, 'Esc closes the Character tip and keeps it on');
    go(pageBefore);
    step('settings');
    // Developer mode: test server and sample listings appear.
    await set({ developer_mode: true, show_dev_listings: true });
    expect(S.servers.has('local') && all().filter((s) => s.source === 'dev').length === 6 && !$('#nav-developer').hidden, 'developer entries');
    go('servers');
    S.search = 'harbor'; expect(filtered().length === 1 && filtered()[0].name === 'Harbor Lights Roleplay', 'search');
    S.search = ''; S.region = 'EU West'; expect(filtered().length === 2 && filtered().every((s) => s.region === 'EU West'), 'region filter');
    S.region = ''; S.mode = 'Racing'; expect(filtered().length === 2, 'mode filter');
    S.mode = ''; S.notFull = true; S.hasPlayers = true; expect(filtered().every((s) => s.players > 0), 'player filters');
    S.notFull = false; S.hasPlayers = false; renderServers();
    if (S.runtimePackage) await expectReject(msix.request('launcher.local', { action: 'start' }), 'start_failed');
    step('search and filters');
    await act('launcher.favourite', { id: 'dev-2', on: true });
    await reload();
    expect(S.servers.get('dev-2').favourite, 'favourite set');
    S.view = 'favourites'; expect(filtered().some((s) => s.id === 'dev-2'), 'favourites view'); S.view = 'all';
    await act('launcher.favourite', { id: 'dev-2', on: false });
    step('favourites');
    openDetails('dev-3');
    expect(!$('#details').hidden && $('#detail-join').disabled, 'sample details, not joinable');
    await expectReject(msix.request('launcher.connect', { id: 'dev-3' }), 'not_connectable');
    closeDetails();
    step('details');
    // A failing launcher step (out of memory, as on 2026-12-16) ends only that step: the request gets an error answer,
    // the page a launcher.fault each, and the launcher goes on answering.
    const faults = [];
    const offFault = msix.on('launcher.fault', (f) => faults.push(f));
    await expectReject(msix.request('launcher.selftest_stage', { kind: 'fault' }), 'out_of_memory');
    await until(() => faults.length >= 2, 5000, 'two launcher.fault events');
    offFault();
    expect(faults.every((f) => f.memory && /low on memory/.test(f.message)), 'faults say Windows is low on memory');
    expect(faults.some((f) => f.where.includes('launcher.selftest_stage')) && faults.some((f) => f.where === 'the self-test'), 'request and posted work both reported');
    await reload();
    step('faults');
    // A game client whose exit could not be handed to the UI thread (out of memory): the next tick hands it over again,
    // so the launcher does not go on treating the client as running.
    const lostLogs = [];
    const offLost = msix.on('launcher.log', (l) => lostLogs.push(l));
    await msix.request('launcher.selftest_stage', { kind: 'lost_exit' });
    await until(() => lostLogs.some((l) => l.source === 'launcher' && /exit was lost on the way to the UI thread/.test(l.text)), 8000, 'lost client exit handed over again');
    await until(() => lostLogs.some((l) => l.source === 'client' && /exited with code 0/.test(l.text)), 5000, 'the client exit handled');
    // The launcher no longer holds the ended client: another may start (it would be refused 'busy' otherwise).
    await msix.request('launcher.selftest_stage', { kind: 'lost_exit' });
    await until(() => lostLogs.filter((l) => l.source === 'client' && /exited with code 0/.test(l.text)).length >= 2, 8000, 'the second client exit handled');
    offLost();
    step('lost exit');
    // Add a server by address (a closed port): it shows offline, and joining fails cleanly.
    const bad = await act('launcher.add_server', { name: 'Closed port', host: '127.0.0.1', port: 1 });
    await expectReject(msix.request('launcher.add_server', { host: 'bad host!', port: 30120 }), 'invalid_host');
    await reload();
    await until(() => S.servers.get(bad.id).reach === 'offline', 12000, 'closed port reported offline');
    if (S.runtimePackage) {
      await expectReject(msix.request('launcher.connect', { id: bad.id }), 'unsupported_host');
      const reports = (await msix.request('launcher.storage', { action: 'state' })).default.replace(/hosts$/i, 'play-reports.json');
      expect(!(await msix.request('launcher.selftest_stage', { kind: 'exists', path: reports })).exists, 'a self-test sends no play report');
      await expectReject(msix.request('launcher.add_server', { host: '127.0.0.1', port: 1, trusted_pin: 'invalid' }), 'invalid_pin');
      step('runtime requires host and validates explicit server pin');
    } else if (S.clientAvailable) {
      await join(bad.id);
      await until(() => S.connection.state === 'failed', 20000, 'failure on a closed port');
      expect(S.connection.last_error.length > 0, 'failure reason shown');
    } else {
      await expectReject(msix.request('launcher.connect', { id: bad.id }), 'client_missing');
    }
    await act('launcher.remove_server', { id: bad.id });
    step('add, fail, remove');
    // The directory: whatever answers at the configured address (A009 sixm-directory, or nothing).
    await until(() => S.directory.state === 'ok' || S.directory.state === 'error', 12000, 'directory read');
    step('directory ' + (S.directory.state === 'ok' ? S.directory.count + ' listed' : 'unavailable (' + S.directory.message + ')'));
    if (!S.clientAvailable || S.runtimePackage) {
      step(S.runtimePackage ? 'freeroam admission checks passed' : 'live connection skipped (sixm-client.exe not found)');
      await msix.request('launcher.selftest_result', { ok: true, detail: steps.join(', ') });
      return;
    }
    // Real connection: start the SixM test server, check it, join, leave.
    await act('launcher.local', { action: 'start' });
    await until(() => S.local.running, 10000, 'test server listening');
    await act('launcher.query', { id: 'local' });
    await until(() => S.servers.get('local').reach === 'online' && S.servers.get('local').ping_ms != null, 8000, 'test server status');
    const ls = S.servers.get('local');
    step('test server ' + ls.ping_ms + ' ms by ' + ls.measured_by);
    await join('local');
    await until(() => S.connection.state === 'connected', 15000, 'connected');
    expect(S.connection.join_ms > 0 && S.connection.session > 0, 'session details');
    await until(() => S.servers.get('local').players >= 1, 6000, 'server counts the player');
    await expectReject(msix.request('launcher.connect', { id: 'local' }), 'busy');
    go('home');
    expect($('#page-home').textContent.includes('Now playing') && $('#session').textContent.includes('Playing'), 'home and sidebar show the session');
    expect(S.servers.get('local').recent === 0, 'recent server');
    step('joined in ' + S.connection.join_ms + ' ms');
    await leave();
    await until(() => S.connection.state === 'idle', 8000, 'left');
    go('developer');
    await loadDiag();
    const graceful = S.diag.log.some((l) => l.source === 'client' && l.text.startsWith('leaving'));
    await until(() => (S.servers.get('local').players ?? 0) === 0, 6000, 'server dropped the player');
    step('left ' + (graceful ? 'gracefully' : '(older client: ended on Ctrl+Break)'));
    expect(S.diag.client.exists && S.diag.log.some((l) => l.source === 'server' && l.text.includes('join')), 'diagnostics');
    step('developer page');
    await act('launcher.local', { action: 'stop' });
    await until(() => !S.local.running, 6000, 'test server stopped');
    await accountSelftest(step, expect);
    await installSelftest(step, expect, expectReject);
    await set({ developer_mode: false, show_dev_listings: false });
    expect(!S.servers.has('local') && $('#nav-developer').hidden && S.page !== 'developer', 'developer mode off');
    step('developer mode off');
    await msix.request('launcher.selftest_result', { ok: true, detail: steps.join(', ') });
  } catch (e) {
    await msix.request('launcher.selftest_result', { ok: false, detail: (e.message || String(e)) + ' after: ' + steps.join(', ') }).catch(() => {});
  }
}

// B005: accounts through the real Account page, against the local account service
// (`npm run dev` in examples/ui/accounts). Skipped, and reported, when it is not running.
async function accountSelftest(step, expect) {
  const click = (sel) => { const b = $(sel); expect(b && !b.disabled, 'button ' + sel + ' (account ' + S.account.state + ', view ' + S.accountView + ', page ' + S.page + ')'); b.click(); };
  const type = (sel, v) => { const i = $(sel); expect(!!i, 'field ' + sel); i.value = v; i.dispatchEvent(new Event('input')); };
  const outbox = async (email, subject) => {
    const r = await msix.request('launcher.account_dev', { action: 'outbox', email });
    const m = ((r.body && r.body.messages) || []).find((x) => x.subject.includes(subject));
    expect(m && m.link, subject + ' email in the development outbox');
    return m;
  };
  await msix.request('launcher.account', { action: 'refresh' });
  await until(() => S.account.state !== 'checking', 5000, 'account status').catch(() => {});
  // A build without a local account service (the production channel) refuses the outbox: skipped as well.
  const probe = await msix.request('launcher.account_dev', { action: 'outbox', email: 'nobody@example.test' }).catch(() => ({ status: 0 }));
  if (probe.status !== 200) { step('accounts skipped (no account service at ' + S.account.service + ')'); return; }
  if (S.account.state === 'signed_in') await msix.request('launcher.account', { action: 'sign_out' });
  const email = 'launcher-' + Math.random().toString(36).slice(2, 8) + '@example.test', password = 'launcher-password-42';
  go('account');
  S.accountView = 'sign_in';
  try { renderAccount(); } catch (e) { expect(false, 'account page renders: ' + e.message + ' / ' + String(e.stack).slice(0, 300)); }
  click('#acct-to-sign-up');
  type('#acct-name', 'Selftest Pilot'); type('#acct-email', email); type('#acct-password', password); type('#acct-confirm', password);
  click('#acct-submit');
  await until(() => S.accountView === 'verify', 10000, 'sign-up');
  expect($('#page-account').textContent.includes(email), 'check-your-email view');
  step('account created');
  // Not verified yet: sign-in is refused with a way to resend.
  S.accountView = 'sign_in'; renderAccount();
  type('#acct-email', email); type('#acct-password', password);
  click('#acct-submit');
  await until(() => !S.accountBusy && $('#account-error'), 10000, 'unverified refusal');
  if (S.accountErrorCode === 'rate_limited') { // earlier runs used up this minute's sign-in attempts
    step('sign-in rate limit reached; waiting a minute');
    await wait(61000);
    type('#acct-password', password);
    click('#acct-submit');
    await until(() => !S.accountBusy && $('#account-error'), 10000, 'unverified refusal');
  }
  expect(S.accountErrorCode === 'unverified' && $('#account-error').textContent.includes('Send again'), 'unverified sign-in refused (got ' + S.accountErrorCode + ')');
  // Verify with the emailed link (the development outbox stands in for the mailbox).
  const verify = await outbox(email, 'Verify');
  const followed = await msix.request('launcher.account_dev', { action: 'follow', link: verify.link });
  expect(followed.status === 302, 'verification link accepted');
  step('email verified');
  type('#acct-password', password);
  click('#acct-submit');
  await until(() => S.account.state === 'signed_in', 10000, 'signed in');
  expect(/^sxm_[0-9a-z]{10}$/.test(S.account.player_id) && $('#nav-account-name').textContent === 'Selftest Pilot' && $('#acct-player-id').textContent === S.account.player_id,
    'profile, player id and sidebar');
  const playerId = S.account.player_id;
  step('signed in as ' + playerId);
  type('#acct-name', 'Selftest Renamed');
  [...$('#page-account').querySelectorAll('button')].find((b) => b.textContent === 'Save').click();
  await until(() => S.account.display_name === 'Selftest Renamed', 8000, 'rename');
  await msix.request('launcher.account', { action: 'refresh' });
  await until(() => S.account.state === 'signed_in' && S.account.player_id === playerId, 8000, 'session survives a refresh');
  step('profile saved, session kept');
  // Password recovery is requested from the launcher; the email carries the reset page link.
  click('#acct-sign-out');
  await until(() => S.account.state === 'signed_out', 8000, 'signed out');
  await msix.request('launcher.account', { action: 'refresh' });
  expect(S.account.state === 'signed_out' && $('#nav-account-name').textContent === 'Sign in', 'signed out stays signed out');
  step('signed out');
  S.accountView = 'forgot'; S.accountEmail = email; renderAccount();
  click('#acct-submit');
  await until(() => S.accountView === 'forgot_sent', 8000, 'reset requested');
  const reset = await outbox(email, 'Reset');
  expect(reset.link.includes('/api/auth/reset-password/'), 'reset link');
  step('password reset email');
  // B008: sign-in through the browser. In tests the "browser" is SIXM_LAUNCHER_BROWSER (developer
  // mode only), e.g. examples/ui/accounts/test/fake-browser.mjs, which does the website's part:
  // a new verified account, a chosen avatar, and approval. The launcher's loopback listener and
  // its PKCE code exchange are the real ones.
  if (!S.account.browser_test) { step('browser sign-in skipped (SIXM_LAUNCHER_BROWSER not set)'); return; }
  S.accountView = 'browser'; renderAccount();
  click('#acct-browser');
  await until(() => S.account.browser, 8000, 'waiting for the browser');
  expect($('#page-account').textContent.includes('Finish in your browser'), 'waiting view');
  await until(() => S.account.state === 'signed_in', 30000, 'browser sign-in (' + (S.account.message || '') + ')');
  expect(S.account.avatar === 'sixm-avatar:v1:spark:teal' && $('#nav-avatar svg.pic') && !S.account.browser, 'profile and avatar from the website');
  step('signed in through the browser');
  click('#acct-sign-out');
  await until(() => S.account.state === 'signed_out', 8000, 'signed out');
  S.accountView = 'browser';
}

// B006: game installation profiles, detection and status, with the synthetic fixtures beside
// the exe (a Whiplash-style folder with only whiplash.ini; a game folder with only metadata).
async function installSelftest(step, expect, expectReject) {
  const fx = params.get('fixtures');
  const call = (args) => msix.request('launcher.install', args);
  let st = await call({ action: 'state' });
  for (const p of st.profiles) await call({ action: 'delete', id: p.id });
  st = await call({ action: 'create', name: 'Selftest', host: 'whiplash' });
  const id = st.active;
  let p = st.profiles.find((x) => x.id === id);
  expect(p && p.host === 'whiplash' && p.status.level === 'incomplete', 'new profile is not set up');
  st = await call({ action: 'update', id, host_dir: fx + '/hosts/Whiplash v2.0' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host_report.state === 'found' && p.host_report.version === '2.0' && p.host_report.version_source === 'folder name', 'Whiplash host detected, version 2.0');
  st = await call({ action: 'update', id, game_dir: fx + '/game' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.game_report.state === 'found' && p.game_report.version === '1.0.2.1' && p.game_report.executable === 'FixtureTitle.exe' && p.game_report.executable_present === false, 'game metadata read: version 1.0.2.1, executable named but not present');
  expect(p.status.level === 'unsupported' && p.status.reasons.some((r) => r.includes('extension loader')), 'Whiplash recognised and unavailable for multiplayer');
  const endpoint = S.runtimePackage ? await msix.request('launcher.add_server', { host: '127.0.0.1', port: 1 }) : null;
  if (endpoint) await expectReject(msix.request('launcher.connect', { id: endpoint.id }), 'unsupported_host');
  step('Whiplash ' + p.host_report.version + ' + game ' + p.game_report.version + ': ' + p.status.label);
  st = await call({ action: 'update', id, host: 'foxhound' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host_report.state === 'not_recognised' && p.status.level === 'incomplete', 'Foxhound not recognised in a Whiplash folder');
  await expectReject(call({ action: 'update', id, host_dir: 'C:/no/such/folder' }), 'invalid_folder');
  // A015: VODKA is recognised by the release build ID in vodka.exe (read, never run).
  st = await call({ action: 'update', id, host: 'vodka', host_dir: fx + '/hosts/VODKA 0.5.4' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host_report.state === 'found' && p.host_report.version === '0.5.4' && p.host_report.version_source === 'build ID', 'VODKA 0.5.4 detected by its build ID');
  expect(p.status.level === 'experimental', 'VODKA marked experimental');
  // The recognised host is still the source folder. Join requires SixM's own copy.
  if (endpoint) await expectReject(msix.request('launcher.connect', { id: endpoint.id }), 'host_missing');
  step('VODKA ' + p.host_report.version + ': ' + p.status.label);
  // A folder that does not answer (a dead network drive): "Checking…" while the window goes on, then a plain sentence, and
  // no Join or Prepare; found again once it answers.
  const silent = (on) => msix.request('launcher.selftest_stage', { kind: 'folders_silent', on });
  await silent(true);
  const asked = performance.now();
  S.install = st = await call({ action: 'update', id, host_dir: p.host_dir });
  p = activeInstall();
  expect(p.host_report.state === 'checking' && checking(p) && !p.multiplayer.join && p.multiplayer.state === 'checking' && performance.now() - asked < 2000, 'a slow folder: checking, answered at once');
  await until(() => activeInstall().host_report.state === 'unreachable', 8000, 'a silent folder is said to be unreachable');
  p = activeInstall();
  expect(/drive or network share/.test(p.host_report.message) && p.multiplayer.state === 'unreachable' && !p.multiplayer.join, 'with a sentence that says what to check');
  if (endpoint) {
    await expectReject(msix.request('launcher.connect', { id: endpoint.id }), 'folder_unreachable');
    await expectReject(call({ action: 'prepare', id }), 'setup_failed');
  }
  await silent(false);
  await until(() => activeInstall().host_report.state === 'found', 8000, 'found once the folder answers');
  step('a folder that does not answer');
  // VODKA RDNA (AMD Radeon): a choice of its own, prepared as host "vodka"; its folder (play.ps1 beside vodka.exe) names it.
  expect(st.hosts.some((x) => x.id === 'vodka' && x.choice === 'VODKA or Vodka Continued (NVIDIA RTX)') && st.hosts.some((x) => x.id === 'vodka-rdna' && x.choice === 'VODKA RDNA (AMD Radeon)' && x.host === 'vodka'),
    'VODKA (NVIDIA RTX) and VODKA RDNA (AMD Radeon) are two named choices');
  st = await call({ action: 'update', id, host: 'vodka-rdna', host_dir: fx + '/hosts/VODKA RDNA 1.4.0' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host === 'vodka' && p.host_choice === 'vodka-rdna' && p.rdna && p.host_label === 'VODKA RDNA' && p.host_report.version === 'rdna-1.4.0' && hostLine(p) === 'VODKA RDNA 1.4.0',
    'VODKA RDNA chosen: the VODKA host profile, named VODKA RDNA 1.4.0');
  expect(p.status.level === 'experimental' && !/NVIDIA RTX cards only/.test(p.multiplayer.reason), 'VODKA RDNA is not told it needs NVIDIA');
  S.instSel = id;
  await call({ action: 'activate', id });
  go('installations');
  await loadInstall();
  expect($('#install-host').value === 'vodka-rdna' && $('#install-host').selectedOptions[0].textContent === 'VODKA RDNA (AMD Radeon)', 'the list shows VODKA RDNA (AMD Radeon) selected');
  expect($('#install-rdna-guide') && /Load your save in VODKA RDNA once.*Close it.*Prepare for multiplayer.*No ZIP needed/.test($('#install-rdna-guide').textContent) && /^(https:\/\/.+)?$/.test($('#install-rdna-release')?.title || ''),
    'one short guide: where to get it, start it once, then Prepare (no ZIP)');
  expect($('#install-version').textContent === '1.4.0', 'the version reads 1.4.0');
  const rdnaDetect = await call({ action: 'detect', host: 'vodka-rdna', id });
  expect(Array.isArray(rdnaDetect.games) && rdnaDetect.choices.every(c=>c.host === 'vodka-rdna') &&
    rdnaDetect.choices.some(c=>c.reviewed && c.version === 'rdna-1.4.0' && c.path.includes('launcher_fixtures')),
    'Detect finds the RDNA fixture by build ID and respects the selected port');
  expect(rdnaDetect.archive === '', 'Detect never offers a VODKA ZIP for VODKA RDNA');
  st = await call({ action: 'update', id, host: 'vodka', host_dir: fx + '/hosts/VODKA RDNA 1.4.0' });
  expect(st.profiles.find((x) => x.id === id).host_choice === 'vodka-rdna', 'a VODKA RDNA folder chosen as VODKA is still named VODKA RDNA');
  st = await call({ action: 'update', id, host: 'vodka-rdna', host_dir: fx + '/hosts/VODKA 0.5.4' });
  p = st.profiles.find((x) => x.id === id);
  // 0.2.41.8: the player's choice stays (it used to snap back to VODKA); the page says the folder is the NVIDIA one.
  expect(p.host_choice === 'vodka-rdna' && p.rdna && p.rdna_folder_mismatch, 'VODKA RDNA chosen stays chosen, and the NVIDIA folder is called out');
  // 0.2.42: a folder without play.ps1 or the README and with a build SixM does not know (VODKA RDNA's own launcher can
  // leave both out): the choice stands, the folder is named VODKA RDNA, and no NVIDIA note (that needs a known NVIDIA build).
  // Prepare and Join are told -Fork vodka-rdna.
  st = await call({ action: 'update', id, host: 'vodka-rdna', host_dir: fx + '/hosts/VODKA future' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host_choice === 'vodka-rdna' && p.rdna && !p.rdna_folder_mismatch && p.host_label === 'VODKA RDNA' && p.port && p.port.id === 'vodka-rdna' && p.port.host === 'vodka',
    'VODKA RDNA chosen for an unmarked folder with an unknown build: VODKA RDNA, no NVIDIA note');
  // The fork's README alone (a line "# vodka-rdna") names the folder, as SixM's Prepare and Join scripts read it.
  st = await call({ action: 'update', id, host: 'vodka', host_dir: fx + '/hosts/VODKA RDNA readme' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host_choice === 'vodka-rdna' && p.rdna && p.port && p.port.id === 'vodka-rdna', 'a folder with the vodka-rdna README is VODKA RDNA');
  st = await call({ action: 'update', id, host: 'vodka-rdna', host_dir: fx + '/hosts/VODKA 0.5.4' });
  st = await call({ action: 'update', id, host: 'vodka' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host_choice === 'vodka' && !p.rdna && !p.rdna_folder_mismatch && p.host_label === 'VODKA', 'VODKA (NVIDIA RTX) chosen for that folder is VODKA');
  step('VODKA RDNA ' + 'chosen and recognised');
  // Ports (host catalogue): the folder names its port and how SixM's module gets in; one without a way in says so.
  const smooth = await call({ action: 'identify', host_dir: fx + '/hosts/Smoothlarp' });
  expect(smooth.found && smooth.port.id === 'smoothlarp' && !smooth.port.host && smooth.port.message.includes('no way to load mods'), 'Smoothlarp recognised by the host catalogue');
  const vodkaPort = await call({ action: 'identify', host_dir: fx + '/hosts/VODKA 0.5.4' });
  expect(vodkaPort.port.id === 'vodka' && vodkaPort.port.host === 'vodka' && vodkaPort.port.version === 'build 901ec6ca149c', 'VODKA goes to its host profile');
  await expectReject(call({ action: 'identify', host_dir: fx + '/no-such-folder' }), 'invalid_folder');
  st = await call({ action: 'update', id, host: 'smoothlarp', host_dir: fx + '/hosts/Smoothlarp' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host === 'vodka' && p.host_choice === 'other-port' && p.host_label === 'Smoothlarp' && p.host_report.state === 'not_recognised' && p.host_report.message === p.port.message && !p.host_hint &&
    p.multiplayer.reason === p.port.message && !canPrepare(p) && p.port.instead.label === 'Vodka Continued 1.1.1', 'a Smoothlarp program without a way in: one sentence and what to install instead');
  st = await call({ action: 'update', id, host: 'larp', host_dir: fx + '/hosts/Coroq' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host === 'vodka' && p.host_choice === 'other-port' && p.other_port && p.host_label === 'Coroq' && p.host_report.state === 'found' && p.host_report.version === 'coroq-1.5.1' && p.port.host === 'vodka' &&
    p.port.choice === 'other-port' && !p.host_hint && p.multiplayer.state !== 'missing_dependencies' && hostLine(p) === 'Coroq 1.5.1', 'a Coroq folder chosen as LarpCity becomes Another port, by its own name');
  st = await call({ action: 'update', id, host: 'other-port', host_dir: fx + '/hosts/VODKA 0.5.4' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host_choice === 'vodka' && !p.other_port && p.host_label === 'VODKA', 'a VODKA folder chosen as Another port is VODKA');
  await expectReject(call({ action: 'open_release', release: 'https://example.com' }), 'not_found');
  expect(st.hosts.some((x) => x.id === 'larp-amd') && st.hosts[st.hosts.length - 1].id === 'custom', 'every catalogue port can be chosen; Custom host stays last');
  step('ports: Smoothlarp ' + p.status.label);
  st = await call({ action: 'update', id, host: 'custom', custom_name: 'Test host', host_dir: fx + '/..' });
  p = st.profiles.find((x) => x.id === id);
  expect(p.host_report.state === 'found' && p.status.level === 'unsupported' && p.host_label === 'Test host', 'custom host marked unsupported');
  step('custom host: ' + p.status.label);
  st = await call({ action: 'create', name: 'Second', host: 'larp' });
  expect(st.profiles.length === 2 && st.active !== id, 'second profile');
  st = await call({ action: 'activate', id });
  expect(st.active === id, 'activate');
  S.instSel = id;
  go('installations');
  await loadInstall();
  expect($('#install-mp') && $('#install-mp').textContent === 'Unsupported' && $('.inst-item.selected') && $('.inst-item.selected').dataset.id === id, 'Installations shows the profile and its status');
  for (const x of st.profiles) await call({ action: 'delete', id: x.id });
  st = await call({ action: 'state' });
  expect(st.profiles.length === 0, 'profiles removed');
  step('installation profiles saved and removed');
}

// B011: installations, graphics preferences and their host adapters, safe writing, presets,
// hardware and telemetry fallbacks, server requirements and navigation. Simulated: a synthetic
// prepared Larp 1.3.0 host (text placeholders, real settings.ini format) in the temporary profile.
async function b011Selftest(step, expect, expectReject) {
  const call = (args) => msix.request('launcher.install', args);
  const gfx = (args) => msix.request('launcher.graphics', args);
  const stage = (args) => msix.request('launcher.selftest_stage', args);
  const eff = (g, key) => g.effective.find((e) => e.key === key);
  const fx = params.get('fixtures');

  // Hardware detection (DXGI, CPUID, memory, displays): local, on a worker.
  const t0 = performance.now();
  const hw = await msix.request('launcher.hardware', { refresh: true });
  step('hardware ' + (hw.known ? hw.gpu + ' ' + Math.round(hw.gpu_memory / 1048576) + ' MiB' : 'not detected') + ', ' + hw.cpu_threads + ' threads, ' + hw.displays.length + ' display(s) in ' + Math.round(performance.now() - t0) + ' ms');
  expect(hw.system_memory > 0 && hw.cpu_threads > 0, 'memory and CPU detected');
  // Navigation: every primary page and the bottom ones render.
  const order = [...document.querySelectorAll('#nav button')].map((b) => b.dataset.page);
  expect(order.join(',').startsWith('home,servers,favourites,hosting,character,installations,graphics,controls,mods,performance,diagnostics'), 'sidebar order ' + order.join(','));
  for (const page of ['home', 'servers', 'favourites', 'installations', 'graphics', 'controls', 'mods', 'performance', 'settings']) {
    go(page);
    await wait(60);
    expect($('#page-' + page).classList.contains('active') && $('#page-' + page).textContent.length > 0, page + ' page renders');
  }
  expect(!$('#page-settings').textContent.includes('Prepare for multiplayer') && !$('#page-settings').querySelector('#install-host'), 'Settings no longer holds installations');
  step('navigation');

  // Controls: swap, a refused key, push to talk on a mouse button and a reset, in this test profile's own files.
  const ctlCall = (args) => msix.request('launcher.controls', args);
  const bind = (c, id) => c.actions.find((a) => a.id === id);
  let ctl = await ctlCall({ action: 'state' });
  expect(bind(ctl, 'chat').key === 0x59 && bind(ctl, 'players').key === 0x21 && bind(ctl, 'menu').key === 0x77 && !ctl.conflicts.length, 'controls start at the defaults');
  await expectReject(ctlCall({ action: 'set', id: 'chat', key: 0x21 }), 'conflict');
  ctl = await ctlCall({ action: 'set', id: 'chat', key: 0x21, swap: true });
  expect(bind(ctl, 'chat').key === 0x21 && bind(ctl, 'players').key === 0x59, 'chat and the player list swap keys');
  await expectReject(ctlCall({ action: 'set', id: 'push_to_talk', key: 0x1B }), 'invalid');
  ctl = await ctlCall({ action: 'set', id: 'push_to_talk', key: 0x05 });
  expect(bind(ctl, 'push_to_talk').key === 0x05 && bind(ctl, 'push_to_talk').key_name === 'Mouse 4', 'push to talk on mouse 4');
  // The radio key (0.2.49): comma, another key, none; never push to talk's.
  expect(bind(ctl, 'radio').key === 0xBC && !bind(ctl, 'radio').has_pad, 'the radio is on comma');
  await expectReject(ctlCall({ action: 'set', id: 'radio', key: 0x05 }), 'conflict');
  ctl = await ctlCall({ action: 'set', id: 'radio', key: 0 });
  expect(bind(ctl, 'radio').key === 0, 'no radio key');
  // The DualSense mic button (0.2.43): the HID reader answers (with or without a pad here), push to talk binds it in
  // place of a combination, nothing else may, the page shows it and a reset clears it.
  const mic = await ctlCall({ action: 'ps_mic' });
  expect(typeof mic.held === 'boolean' && mic.presses >= 0 && mic.pads >= 0 && mic.blocked >= 0 && typeof mic.simple === 'boolean',
    'the PS mic reader answers (' + mic.pads + ' DualSense, ' + mic.blocked + ' blocked)');
  ctl = await ctlCall({ action: 'set', id: 'push_to_talk', pad: 0x1000 });
  ctl = await ctlCall({ action: 'set', id: 'push_to_talk', ps_mic: true });
  expect(bind(ctl, 'push_to_talk').ps_mic && bind(ctl, 'push_to_talk').pad === 0 && bind(ctl, 'push_to_talk').pad_name === 'PS Mic button' &&
    bind(ctl, 'push_to_talk').has_ps_mic && !bind(ctl, 'menu').has_ps_mic && !ctl.conflicts.length, 'push to talk on the PS mic button');
  await expectReject(ctlCall({ action: 'set', id: 'menu', ps_mic: true }), 'invalid');
  await expectReject(ctlCall({ action: 'set', id: 'push_to_talk', ps_mic: true, pad: 0 }), 'invalid');
  go('controls');
  await until(() => { const k = $('#page-controls [data-control="push_to_talk"] .c-pad .keycap'); return k && k.textContent === 'PS Mic button' && !k.classList.contains('empty'); },
    3000, 'the PS mic button on the controls page');
  ctl = await ctlCall({ action: 'reset' });
  expect(bind(ctl, 'chat').key === 0x59 && bind(ctl, 'push_to_talk').key === 0x4E && !bind(ctl, 'push_to_talk').ps_mic && bind(ctl, 'radio').key === 0xBC, 'reset all (the PS mic button and the radio too)');
  go('controls');
  await until(() => $('#page-controls [data-control="push_to_talk"]'), 3000, 'controls page');
  step('controls');

  // Installations: create, stage a prepared Larp 1.3.0 host, version detection.
  let st = await call({ action: 'state' });
  for (const p of st.profiles) await call({ action: 'delete', id: p.id });
  st = await call({ action: 'create', name: 'Main', host: 'larp' });
  const id = st.active;
  await stage({ kind: 'larp', id });
  st = await call({ action: 'state' });
  let p = st.profiles.find((x) => x.id === id);
  expect(p.prepared && p.version === '1.3.0' && p.host_report.version_source === 'BUILD.txt', 'prepared Larp 1.3.0 detected from BUILD.txt (' + p.version + ')');
  expect(p.multiplayer && p.multiplayer.state === 'diagnostic' && p.multiplayer.join === false, 'diagnostic launcher does not offer Join');
  expect(p.graphics_preset === 'host-default' && p.last_launch === 0 && p.created > 0, 'new installation: host defaults, never launched');
  const before = await stage({ kind: 'read_settings', id });
  step('installation and version');

  // Storage: the prepared copies move to another folder (here the test profile itself) and back; the installation follows.
  const store = (args) => msix.request('launcher.storage', args);
  let sto = await store({ action: 'state' });
  const settled = async (what) => { for (let t = 0; t < 200; t++) { sto = await store({ action: 'state' }); if (!sto.moving) return; await wait(50); } throw new Error('timed out waiting for ' + what); };
  expect(!sto.custom && !sto.moving && sto.dir === sto.default, 'storage starts at the default folder');
  const profileDir = sto.default.replace(/\\hosts$/i, '');
  await expectReject(store({ action: 'move', dir: profileDir + '\\no-such-folder' }), 'invalid_folder');
  await expectReject(store({ action: 'move', dir: sto.default + '\\' + id }), 'invalid_folder');
  await store({ action: 'move', dir: profileDir });
  await settled('storage move');
  st = await call({ action: 'state' });
  p = st.profiles.find((x) => x.id === id);
  expect(sto.custom && /\\SixM Prepared$/.test(sto.dir) && p.host_dir.startsWith(sto.dir + '\\' + id) && p.prepared, 'prepared copy moved with its installation (' + p.host_dir + ')');
  await store({ action: 'reset' });
  await settled('storage move back');
  st = await call({ action: 'state' });
  p = st.profiles.find((x) => x.id === id);
  expect(!sto.custom && p.host_dir.startsWith(sto.default + '\\' + id) && p.prepared, 'prepared copy moved back to the default');
  go('settings');
  await until(() => $('#storage-dir'), 3000, 'storage setting');
  go('installations');
  await until(() => $('#install-storage'), 3000, 'Storage link from installation');
  $('#install-storage').click();
  await until(() => S.page === 'settings' && $('#storage-dir'), 3000, 'linked Storage setting');
  const storageDir = $('#storage-dir');
  storageDir.value = 'D:\\Games';
  storageDir.dispatchEvent(new Event('input'));
  expect(!$('#storage-move').disabled, 'Pasting a folder enables Move');
  storageDir.value = ' ';
  storageDir.dispatchEvent(new Event('input'));
  expect($('#storage-move').disabled, 'An empty folder name disables Move');
  step('storage');

  // Preset, host and installation layers.
  let g = await gfx({ action: 'assign', install: id, preset: 'performance' });
  expect(g.adapter && g.adapter.label === 'Larp 1.3.0' && g.writable, 'Larp 1.3.0 adapter, writable');
  expect(eff(g, 'upscaler_quality').value === 'performance' && eff(g, 'upscaler_quality').source === 'preset' && eff(g, 'texture_detail').value === 'down1', 'preset values');
  g = await gfx({ action: 'save', install: id, scope: 'host', values: { texture_detail: 'full', sharpening: '0.5' } });
  expect(eff(g, 'texture_detail').value === 'full' && eff(g, 'texture_detail').source === 'host' && eff(g, 'texture_detail').preset_value === 'down1', 'host override wins over the preset and keeps it');
  g = await gfx({ action: 'save', install: id, scope: 'install', values: { texture_detail: 'down2', resolution: '2560x1440', frame_rate: '20', window_mode: 'borderless', first_person: 'on' } });
  expect(eff(g, 'texture_detail').value === 'down2' && eff(g, 'texture_detail').source === 'installation', 'installation override wins');
  expect(eff(g, 'window_mode').state === 'unsupported' && /LARP_DISPLAY_MODE/.test(eff(g, 'window_mode').reason), 'window mode unsupported on Larp 1.3.0, with the reason');
  expect(eff(g, 'frame_rate').state === 'value_unsupported' && eff(g, 'frame_rate').value === '20', '20 fps kept as a preference but not applied');
  expect(eff(g, 'console_profile').state === 'unsupported' && eff(g, 'ray_reconstruction').state === 'unsupported', 'console profile and ray reconstruction unavailable');
  await expectReject(gfx({ action: 'save', install: id, scope: 'install', values: { resolution: '9999x9999' } }), 'invalid_values');
  await expectReject(gfx({ action: 'save', install: id, scope: 'install', values: { 'evil key': 'on' } }), 'invalid_values');
  await expectReject(gfx({ action: 'save', install: id, scope: 'preset', preset: 'quality', values: {} }), 'builtin_preset');
  step('inheritance and unsupported values');

  // Hardware gates: an AMD card cannot take Reflex; the preference stays.
  await stage({ kind: 'hardware_amd' });
  g = await gfx({ action: 'save', install: id, scope: 'install', values: { texture_detail: 'down2', resolution: '2560x1440', frame_rate: '30', window_mode: 'borderless', first_person: 'on', reflex: 'on' } });
  expect(eff(g, 'reflex').state === 'hardware' && /NVIDIA/.test(eff(g, 'reflex').reason), 'Reflex blocked on an AMD card');
  await stage({ kind: 'hardware_unknown' });
  g = await gfx({ action: 'state', install: id });
  expect(eff(g, 'reflex').state === 'applies' && g.hardware && g.hardware.known === false, 'unknown hardware restricts nothing');
  await stage({ kind: 'hardware_amd' });
  step('hardware restrictions');

  // Applying: only SixM's lines change; comments, other keys and sections stay; options.ini for the cap.
  await stage({ kind: 'game_running', on: true });
  await expectReject(gfx({ action: 'apply', install: id }), 'apply_failed');
  await stage({ kind: 'game_running', on: false });
  g = await gfx({ action: 'apply', install: id });
  const rep = g.result.report;
  expect(rep.skipped.some((x) => x.key === 'reflex'), 'Reflex skipped on AMD');
  let after = await stage({ kind: 'read_settings', id });
  const S1 = after.settings, O1 = after.options;
  expect(/^upscaler_mode = performance\r?$/m.test(S1) && /^texture_detail = 2 levels down\r?$/m.test(S1) && /^resolution = 2560x1440\r?$/m.test(S1) &&
    /^upscaler_sharpening = 0\.5\r?$/m.test(S1) && /^first_person = on\r?$/m.test(S1) && /^motion_blur = off\r?$/m.test(S1), 'settings.ini values written');
  expect(S1.includes('upscaler = dlss ; chosen in the game\'s F10 menu') && S1.includes('my_custom_key = 7') && S1.includes('[layer]') &&
    S1.includes('keep_graphics_pipelines = off') && /^reflex = default\r?$/m.test(S1) && S1.includes('\r\n'), 'other lines, comments and CRLF kept');
  expect(/^frame_rate = 30\r?$/m.test(O1) && O1.includes('stream_budget = default'), 'options.ini frame-rate cap');
  expect(!/^window_mode|^display_mode/m.test(S1), 'nothing unsupported written');
  g = await gfx({ action: 'state', install: id });
  expect(g.applied && g.applied.files.length === 2 && !g.install.pending, 'applied record');
  step('applied: ' + rep.written.length + ' written, ' + rep.skipped.length + ' skipped');

  // A key back to default gets the user's original value; a value changed in the game is left alone.
  g = await gfx({ action: 'save', install: id, scope: 'install', values: { texture_detail: 'down2', frame_rate: '30', first_person: 'on' }, apply: true });
  after = await stage({ kind: 'read_settings', id });
  expect(/^resolution = default\r?$/m.test(after.settings) && g.result.report.restored.some((x) => x.key === 'resolution'), 'resolution restored to the original value');
  step('restore on default');

  // Rollback: the files as they were before SixM first changed them.
  g = await gfx({ action: 'rollback', install: id });
  after = await stage({ kind: 'read_settings', id });
  expect(after.settings === before.settings && after.options === before.options, 'rollback restores the original files');
  expect(!g.install.pending && !g.applied, 'rollback leaves no write queued for the next Join');
  step('backup and rollback');

  // Malformed configuration: the file is not touched.
  await stage({ kind: 'corrupt_settings', id });
  const broken = (await stage({ kind: 'read_settings', id })).settings;
  await expectReject(gfx({ action: 'apply', install: id }), 'apply_failed');
  expect((await stage({ kind: 'read_settings', id })).settings === broken, 'malformed settings.ini left unchanged');
  step('malformed configuration refused');

  // Presets: create, rename, duplicate, default, export, import, delete; strict import validation.
  g = await gfx({ action: 'preset_create', install: id, name: 'Streaming', values: { upscaler_quality: 'balanced', motion_blur: 'off' } });
  const mine = g.result.preset;
  g = await gfx({ action: 'preset_rename', preset: mine, name: 'Streaming PC' });
  expect(g.store.presets.some((x) => x.id === mine && x.name === 'Streaming PC'), 'rename');
  g = await gfx({ action: 'preset_duplicate', preset: mine });
  const copy = g.result.preset;
  g = await gfx({ action: 'preset_default', preset: mine });
  expect(g.store.default_preset === mine, 'default preset');
  g = await gfx({ action: 'preset_export', preset: mine });
  const text = g.result.text;
  expect(JSON.parse(text).schema === 'sixm.graphics-preset.v1' && !/[A-Z]:\\|host_dir|token|email/i.test(text), 'export holds settings only');
  g = await msix.request('launcher.graphics_import', { text });
  expect(g.store.presets.some((x) => x.id === g.result.preset && x.name === 'Streaming PC (2)'), 'import with a unique name');
  for (const bad of ['{not json', JSON.stringify({ schema: 'sixm.graphics-preset.v1', name: 'x', values: {}, command: 'calc.exe' }),
    JSON.stringify({ schema: 'sixm.graphics-preset.v1', name: 'x', values: { reflex: 'turbo' } }), JSON.stringify({ schema: 'other', name: 'x', values: {} }),
    JSON.stringify({ schema: 'sixm.graphics-preset.v1', name: '', values: {} })])
    await expectReject(msix.request('launcher.graphics_import', { text: bad }), 'invalid_preset');
  g = await gfx({ action: 'preset_delete', preset: mine });
  expect(g.store.default_preset === 'host-default' && !g.store.presets.some((x) => x.id === mine), 'delete resets the default');
  await gfx({ action: 'preset_delete', preset: copy });
  await expectReject(gfx({ action: 'preset_delete', preset: 'balanced' }), 'builtin_preset');
  step('presets');

  // Duplicate and remove: SixM forgets the entry; no file is deleted.
  st = await call({ action: 'duplicate', id });
  const dup = st.profiles.find((x) => x.id === st.active);
  expect(dup.id !== id && dup.name === 'Main copy' && !dup.prepared && /prepared[\\/]Larp$/i.test(dup.host_dir) && dup.graphics_preset === 'performance', 'duplicate points at the original host and needs its own preparation');
  const checks = (await call({ action: 'validate', id })).validation;
  expect(checks.find((c) => c.name === 'Host folder').ok && checks.some((c) => c.name === 'Graphics settings') && checks.some((c) => c.name === 'Multiplayer'), 'validation checks');
  const prepared = (await call({ action: 'state' })).profiles.find((x) => x.id === id).prepared_root;
  await call({ action: 'delete', id: dup.id });
  await call({ action: 'delete', id });
  expect((await stage({ kind: 'exists', path: prepared + '\\Larp\\data\\7952987A\\settings.ini' })).exists &&
    (await stage({ kind: 'exists', path: fx + '/prepared/Larp/BUILD.txt' })).exists, 'removing installations deletes no files');
  step('duplicate, validate, remove');

  // VODKA: recognised in the user's folder; SixM writes graphics only into its own prepared copy (Prepare with vodka-win64.zip).
  st = await call({ action: 'create', name: 'VODKA', host: 'vodka' });
  st = await call({ action: 'update', id: st.active, host_dir: fx + '/hosts/VODKA 0.5.4', game_dir: fx + '/game' });
  p = st.profiles.find((x) => x.id === st.active);
  expect(p.version === '0.5.4' && p.multiplayer.state === 'missing_dependencies' && !p.multiplayer.join, 'VODKA 0.5.4 without the Agility SDK: missing dependencies');
  await stage({ kind: 'hardware_unknown' });
  g = await gfx({ action: 'assign', install: p.id, preset: 'performance' });
  expect(!g.writable && /Prepare this installation/.test(g.writable_reason), 'VODKA graphics wait for SixM\u2019s prepared copy; the user\u2019s VODKA folder is never written');
  await stage({ kind: 'vodka', id: p.id });
  st = await call({ action: 'state' });
  p = st.profiles.find((x) => x.id === p.id);
  expect(p.prepared && p.version === '0.7.3' && p.multiplayer.state === 'diagnostic', 'prepared VODKA 0.7.3 copy: recognised by its build ID (' + p.version + ', ' + p.multiplayer.state + ')');
  g = await gfx({ action: 'save', install: p.id, scope: 'install', values: { resolution: '1920x1080', vsync: 'on', window_mode: 'windowed', frame_rate: '20', upscaler: 'xess' }, apply: true });
  expect(g.adapter.label === 'VODKA 0.7.3' && !g.adapter.staged && g.writable && g.result.applied && eff(g, 'window_mode').state === 'applies' && eff(g, 'frame_rate').state === 'applies', 'VODKA 0.7.3 settings written to the prepared copy');
  after = await stage({ kind: 'read_settings', id: p.id });
  expect(/display_mode = windowed/.test(after.settings) && /frame_rate = 20/.test(after.settings) && /upscaler = xess/.test(after.settings) &&
    JSON.parse(after.launch_env).env.LARP_RESOLUTION === '1920x1080' && JSON.parse(after.launch_env).env.LARP_VSYNC === '1', 'VODKA settings.ini and launch variables');
  st = await call({ action: 'update', id: p.id, host: 'whiplash', host_dir: fx + '/hosts/Whiplash v2.0' });
  p = st.profiles.find((x) => x.id === p.id);
  g = await gfx({ action: 'state', install: p.id });
  expect(p.multiplayer.state === 'unavailable' && !g.adapter && /cannot join/.test(g.adapter_reason), 'Whiplash: multiplayer unavailable, no graphics adapter');
  step('VODKA prepared copy, Whiplash unavailable');
  // A VODKA release the launcher was not built with: one row in SixM's release table (host-profiles.json) is enough.
  const table = await stage({ kind: 'releases', path: fx + '/releases/host-profiles.json' });
  expect(table.vodka.join() === '0.7.3,0.7.4' && table.larp.join() === '1.3.0,1.3.1' && /host-profiles\.json$/.test(table.source), 'release table read from host-profiles.json (usable rows only; GPU packages folded)');
  st = await call({ action: 'create', name: 'VODKA next', host: 'vodka' });
  st = await call({ action: 'update', id: st.active, host_dir: fx + '/hosts/VODKA future', game_dir: fx + '/game' });
  p = st.profiles.find((x) => x.id === st.active);
  expect(p.version === '0.7.4' && p.multiplayer.state === 'diagnostic' && p.status.level === 'experimental', 'a later VODKA release from the table is recognised and accepted (' + p.version + ', ' + p.multiplayer.state + ')');
  await stage({ kind: 'releases', path: fx + '/releases/missing.json' });
  st = await call({ action: 'state' });
  expect(st.profiles.find((x) => x.id === p.id).version === 'build 0123456789ab', 'without the row it is an unreviewed build again (built-in table)');
  await call({ action: 'delete', id: p.id });
  await stage({ kind: 'releases', path: '' });
  step('release table: a new VODKA release is one row');

  // Server requirements (A014 status fields), checked before Join.
  const srv = await msix.request('launcher.add_server', { name: 'Requirements', host: '127.0.0.1', port: 1 });
  let row = await stage({ kind: 'server_status', id: srv.id, status: { requires: ['vehicles'], hosts: ['larp', 'vodka'] } });
  expect(row.compat.state === 'incompatible' && row.requires[0] === 'vehicles' && row.hosts.join() === 'larp,vodka', 'requirements recorded and checked');
  await reload();
  go('servers');
  openDetails(srv.id);
  expect($('#detail-join').disabled && $('#detail-compat').textContent.includes('admits'), 'Join explains the requirement');
  closeDetails();
  row = await stage({ kind: 'server_status', id: srv.id, status: { requires: [], hosts: [] } });
  expect(row.compat.state === 'open', 'requirements cleared');
  await msix.request('launcher.remove_server', { id: srv.id });
  step('server requirements');

  // Performance: real samples only; FPS and network details reported as unavailable.
  go('performance');
  await until(() => S.perf && S.perf.latest && S.perf.history.length >= 2, 8000, 'telemetry samples');
  const perf = S.perf;
  expect(perf.latest.memory_total > 0 && perf.latest.game_pid == null && perf.unavailable.fps.includes('F9') && perf.unavailable.packet_loss, 'system telemetry, no game, unavailable reasons');
  expect($('#page-performance').textContent.includes('Unavailable') && $('#perf-session'), 'performance page shows unavailable values');
  go('home');
  await wait(100);
  expect(!perfTimer, 'sampling stops when the page closes');
  step('performance: CPU ' + (perf.latest.system_cpu ?? '—') + ' %, GPU counters ' + (perf.latest.gpu != null ? 'yes' : 'no'));

  // Diagnostic export: no account details, paths relative to the profile.
  const report = await msix.request('launcher.diagnostics_export');
  const doc = JSON.parse(report.text);
  expect(doc.report === 'sixm.launcher-diagnostics.v1' && !/token|password/i.test(JSON.stringify(doc.connection)) && doc.installations.length >= 1, 'diagnostic export');
  step('diagnostic export');

  // The Play page shows the launch profile; the graphics page renders for the active installation.
  go('home');
  await loadInstall();
  expect($('#launch-profile') && $('#play-install') && $('#play-preset') && $('#play-mp'), 'Play shows the launch profile');
  go('graphics');
  await until(() => $('#gfx-apply'), 6000, 'graphics page');
  expect($('#gfx-host').textContent.startsWith('Whiplash') && $('#gfx-no-adapter'), 'graphics page explains an unavailable adapter');
  for (const x of (await call({ action: 'state' })).profiles) await call({ action: 'delete', id: x.id });
  step('pages');
}

// C017: the Mods page, presets, server rules and the Join choice, with the synthetic packages in
// launcher_fixtures/mods (text files only). Nothing is run; native staging is exercised only inside the
// temporary self-test profile.
async function c017Selftest(step, expect, expectReject) {
  const call = (args) => msix.request('launcher.install', args);
  const md = (args) => msix.request('launcher.mods', args);
  const stage = (args) => msix.request('launcher.selftest_stage', args);
  const fx = params.get('fixtures');
  const sep = fx.includes('\\') ? '\\' : '/';
  const fixture = (name) => fx + sep + 'mods' + sep + name;

  // Navigation: Mods sits between Graphics and Performance; every page still renders.
  const order = [...document.querySelectorAll('#nav button')].map((b) => b.dataset.page);
  expect(order.join(',').startsWith('home,servers,favourites,hosting,character,installations,graphics,controls,mods,performance,diagnostics'), 'sidebar order ' + order.join(','));
  // A prepared Larp 1.3.0 installation (synthetic).
  let st = await call({ action: 'state' });
  for (const p of st.profiles) await call({ action: 'delete', id: p.id });
  st = await call({ action: 'create', name: 'Main', host: 'larp' });
  const id = st.active;
  await stage({ kind: 'larp', id });
  await loadInstall();
  let m = await md({ action: 'state', install: id });
  expect(m.presets.map((p) => p.id).join(',') === 'clean,freeroam,cinematic,developer', 'built-in and starter presets ' + m.presets.map((p) => p.id));
  expect(m.active_preset === 'clean' && m.default_preset === 'clean' && !m.native_staging, 'clean default, no native staging');
  expect(m.target.host === 'larp' && m.target.version === '1.3.0', 'target host ' + m.target.host + ' ' + m.target.version);
  step('defaults');

  // Import: a folder package, the same again, a configuration package, and a package with a program.
  m = await md({ action: 'import', install: id, path: fixture('example-camera') });
  const cam = m.result.lid;
  let rec = m.records.find((r) => r.lid === cam);
  expect(rec.security === 'no_problem_found' && rec.compat.state === 'experimental' && rec.compat.evidence === 'declared', 'camera: ' + rec.security + ' ' + rec.compat.state);
  expect(rec.compat.multiplayer.includes('not established'), 'multiplayer use not established');
  expect(rec.original.startsWith('%USERPROFILE%') || !rec.original.includes('\\Users\\'), 'original location masked');
  m = await md({ action: 'import', install: id, path: fixture('example-camera') });
  expect(m.result.duplicate && m.records.length === 1, 'duplicate import recognised');
  m = await md({ action: 'import', install: id, path: fixture('example-diagnostics') });
  const diag = m.result.lid;
  m = await md({ action: 'import', install: id, path: fixture('blocked-program') });
  const bad = m.result.lid;
  rec = m.records.find((r) => r.lid === bad);
  expect(rec.security === 'blocked' && rec.compat.state === 'quarantined' && !rec.stored, 'program package quarantined, nothing kept');
  await expectReject(md({ action: 'approve', install: id, lid: bad }), 'blocked');
  await expectReject(md({ action: 'import', install: id, path: 'relative\\path' }), 'bad_path');
  step('imports ' + m.records.length);

  // Approval and presets: nothing unapproved can be selected; the locked clean preset never changes.
  await expectReject(md({ action: 'preset_add', install: id, preset: 'freeroam', lid: cam }), 'not_approved');
  await md({ action: 'approve', install: id, lid: cam });
  await md({ action: 'approve', install: id, lid: diag });
  await expectReject(md({ action: 'preset_add', install: id, preset: 'clean', lid: cam }), 'builtin_preset');
  await md({ action: 'preset_add', install: id, preset: 'freeroam', lid: cam });
  m = await md({ action: 'preset_assign', install: id, preset: 'freeroam' });
  expect(m.active_preset === 'freeroam', 'freeroam assigned to the installation');
  const fr = m.presets.find((p) => p.id === 'freeroam');
  expect(fr.items.length === 1 && fr.check.problems === 0 && fr.installs === 1, 'freeroam preset usable');
  m = await md({ action: 'preset_create', install: id, name: 'Cinematic' });
  const own = m.result.preset;
  expect(m.presets.find((p) => p.id === own).name === 'Cinematic (2)', 'unique preset names');
  m = await md({ action: 'preset_rename', install: id, preset: own, name: 'Screenshots' });
  m = await md({ action: 'preset_duplicate', install: id, preset: 'freeroam' });
  const copy = m.result.preset;
  expect(m.presets.find((p) => p.id === copy).items.length === 1, 'duplicate keeps items');
  const exported = (await md({ action: 'preset_export', install: id, preset: 'freeroam' })).result.text;
  expect(!exported.includes(fx.slice(0, 12)) && !exported.includes('lid') && exported.includes('sha256'), 'export holds identities only');
  m = await md({ action: 'preset_import', install: id, text: exported });
  expect(m.presets.find((p) => p.id === m.result.preset).items[0].lid === cam, 'import resolves the package by hash');
  await expectReject(md({ action: 'preset_import', install: id, text: '{"schema":"sixm.mod-preset.v1","name":"x","mods":[],"run":"calc"}' }), 'invalid_preset');
  await md({ action: 'preset_delete', install: id, preset: copy });
  await md({ action: 'preset_delete', install: id, preset: m.result.preset });
  await expectReject(md({ action: 'preset_delete', install: id, preset: 'clean' }), 'builtin_preset');
  step('presets');

  // Servers: one advertises no rules (standard), one modded freeroam that allows camera extensions.
  const plain = await msix.request('launcher.add_server', { name: 'C017 standard', host: '127.0.0.1', port: 1 });
  const free = await msix.request('launcher.add_server', { name: 'C017 freeroam', host: '127.0.0.1', port: 2 });
  await stage({ kind: 'server_status', id: plain.id, status: { name: 'C017 standard' } });
  const camera = fr.items[0];
  const fs = await stage({ kind: 'server_status', id: free.id, status: { name: 'C017 freeroam', mods: { schema: 'sixm.mod-policy.v1', mode: 'freeroam', extensions: true, allowed: [{ id: camera.id, versions: [camera.version], sha256: [camera.sha256] }], categories: ['camera'], gameplay: ['vehicle_spawn'], restricted: ['invincibility'] } } });
  expect(fs.mods.advertised && fs.mods.modded && fs.mods.label === 'Modded freeroam', 'freeroam policy parsed');
  await reload();
  let c = await md({ action: 'check', install: id, server: plain.id });
  expect(c.check.state === 'prohibited' && c.compatible.some((p) => p.id === 'clean') && !c.compatible.some((p) => p.id === 'freeroam'), 'standard server refuses the freeroam preset');
  c = await md({ action: 'check', install: id, server: free.id });
  expect(c.check.state === 'ok', 'freeroam server permits the camera extension');
  go('servers');
  await wait(60);
  S.rules = 'freeroam';
  renderServerRows();
  let rows = [...document.querySelectorAll('#server-list .row')].map((r) => r.dataset.id);
  expect(rows.length === 1 && rows[0] === free.id && document.querySelector('#server-list .tag.modded'), 'rules filter: modded freeroam ' + rows.join(','));
  S.rules = 'standard';
  renderServerRows();
  rows = [...document.querySelectorAll('#server-list .row')].map((r) => r.dataset.id);
  expect(rows.includes(plain.id) && !rows.includes(free.id), 'rules filter: standard');
  S.rules = '';
  openDetails(free.id);
  await until(() => $('#detail-mods-check'), 5000, 'policy and preset check in server details');
  expect($('#detail-rules').textContent === 'Modded freeroam' && /vehicle_spawn/.test($('#detail-mods').textContent), 'details show the advertised rules');
  closeDetails();
  step('server rules');

  // Join: the standard server does not permit the preset. The player chooses; the saved preset stays.
  const clientWas = S.clientAvailable;
  S.clientAvailable = true; // the mod check comes before anything else Join needs
  const joining = join(plain.id).catch(() => {});
  await until(() => $('#mods-choice'), 5000, 'mods choice dialog');
  expect($('[data-choice="clean"]') && $('#mods-choice-disable'), 'offers Clean Multiplayer and turning the extension off');
  $('#mods-choice-back').click();
  await joining;
  expect(S.connection.state !== 'launching', 'Go back does not join');
  const joining2 = join(plain.id).catch(() => {});
  await until(() => $('#mods-choice'), 5000, 'mods choice dialog again');
  $('[data-choice="clean"]').click();
  await joining2; // the join itself stops later in this self-test (no runtime), which is fine here
  S.clientAvailable = clientWas;
  m = await md({ action: 'state', install: id });
  expect(m.active_preset === 'freeroam', 'the saved preset is unchanged by a join choice');
  step('join choice');

  // Session preparation inside the self-test profile: refused by policy, skipped while native staging is
  // off, staged and cleaned up when the self-test turns it on.
  const host = S.install.profiles.find((p) => p.id === id).host_dir;
  const staged = host + sep + 'mods' + sep + 'example-camera.asi';
  m = await md({ action: 'selftest_prepare', install: id, server: plain.id });
  expect(m.result.state === 'prohibited', 'prepare refused on the standard server');
  m = await md({ action: 'selftest_prepare', install: id, server: free.id });
  expect(m.result.state === 'ok' && m.result.prepared.staged.length === 0 && m.result.prepared.skipped.length === 1, 'native extension not staged by default');
  expect(!(await stage({ kind: 'exists', path: staged })).exists, 'nothing in the host mods folder');
  m = await md({ action: 'selftest_prepare', install: id, server: plain.id, preset: 'clean' });
  expect(m.result.state === 'ok' && m.result.temporary, 'a one-join clean choice is accepted');
  await md({ action: 'selftest_native', install: id, on: true });
  m = await md({ action: 'selftest_prepare', install: id, server: free.id });
  expect(m.result.prepared.staged.length === 1 && (await stage({ kind: 'exists', path: staged })).exists, 'staged into the SixM-owned profile');
  m = await md({ action: 'selftest_cleanup', install: id });
  expect(m.result.removed.length === 1 && !(await stage({ kind: 'exists', path: staged })).exists, 'removed after the session');
  expect((await stage({ kind: 'exists', path: host + sep + 'mods' + sep + 'sixm-larp-callback.asi' })).exists, 'SixM components untouched');
  await md({ action: 'selftest_native', install: id, on: false });
  step('preparation and cleanup');

  // The page: library, details, filters, presets and the explanation; the Play strip.
  go('mods');
  await until(() => $('#mods-split'), 5000, 'mods page');
  expect(document.querySelectorAll('#mods-split .inst-item').length === 3, 'three packages listed');
  S.modSel = bad;
  renderMods();
  expect(/program/.test($('#mod-findings').textContent) && !$('#mod-approve'), 'blocked package: findings, no approval');
  S.modState = 'usable';
  renderMods();
  expect(document.querySelectorAll('#mods-split .inst-item').length === 2, 'usable filter');
  S.modState = '';
  S.modSel = cam;
  renderMods();
  expect($('#mod-compat').textContent === 'Experimental' && $('#mod-detail [data-preset="freeroam"]').checked, 'camera details');
  for (const tab of ['presets', 'about', 'library']) { S.modTab = tab; renderMods(); await wait(20); }
  go('home');
  await until(() => $('#play-mods') && $('#play-mods').value === 'freeroam', 5000, 'Play strip mod preset');
  step('page');

  // Removing the library copy never touches the original; diagnostics carry no package paths.
  m = await md({ action: 'remove', install: id, lid: cam });
  expect(!m.records.some((r) => r.lid === cam) && !m.presets.find((p) => p.id === 'freeroam').items.length, 'removed from library and presets');
  expect((await stage({ kind: 'exists', path: fixture('example-camera') + sep + 'example-camera.asi' })).exists, 'original package untouched');
  const report = (await msix.request('launcher.diagnostics_export', {})).text;
  const modsDiag = JSON.stringify(JSON.parse(report).mods || null);
  expect(modsDiag !== 'null' && !modsDiag.includes('launcher_fixtures') && !/[A-Za-z]:\\/.test(modsDiag), 'diagnostics: mod summary, no package locations');
  for (const page of ['home', 'servers', 'favourites', 'installations', 'graphics', 'mods', 'performance', 'settings']) { go(page); await wait(40); }
  step('removal and diagnostics');
}
