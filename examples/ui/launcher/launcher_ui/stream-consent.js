// Server-sent game content (SixM docs/developers/STREAM_CONTENT.md): when the launcher asks the player again. No DOM here:
// tests/stream-consent.test.mjs runs it under node; app.js streamChoice() draws the question.
'use strict';
(function (root) {
  const ANSWERS = ['all', 'required', 'none'];
  // The kinds an offer holds, as the server's status counts them.
  const kinds = (offer) => [['sounds', offer.sounds], ['textures', offer.textures], ['models', offer.models]]
    .filter(([, n]) => n > 0).map(([k]) => k);
  // Match the exact offer before using a saved decision.
  const approval = o => [o.digest, o.bytes, o.required_bytes, o.sounds, o.textures, o.models].join('.');
  function remembered(saved, offer) {
    if (!saved || typeof saved !== 'object' || !ANSWERS.includes(saved.answer) || !offer || !(offer.files > 0)) return null;
    if (saved.approval !== approval(offer)) return null;
    if (saved.answer === 'none' && offer.required_bytes > 0) return null;
    if (saved.answer === 'required' && !(offer.required_bytes > 0)) return 'none';
    return saved.answer;
  }
  // What is kept for the server after the player answered.
  const record = (offer, answer) => ({ approval: approval(offer), answer });
  // A size for people.
  const size = (b) => (b >= 1048576 ? (b / 1048576).toFixed(b >= 104857600 ? 0 : 1) + ' MB' : Math.max(1, Math.round(b / 1024)) + ' KB');
  const StreamConsent = { ANSWERS, kinds, approval, remembered, record, size };
  if (typeof module !== 'undefined' && module.exports) module.exports = StreamConsent;
  else root.StreamConsent = StreamConsent;
})(typeof window !== 'undefined' ? window : globalThis);
