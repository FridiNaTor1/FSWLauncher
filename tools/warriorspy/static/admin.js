// SPDX-License-Identifier: MIT
// The admin panel's live preview of the news ticker: the text as typed, scrolling at the game's pace (60 pixels a
// second across a 640-pixel-wide menu, scaled to the preview's width).
'use strict';
(function () {
  const input = document.getElementById('news');
  const preview = document.getElementById('preview');
  const count = document.getElementById('count');
  if (!input || !preview) return;
  const band = preview.parentElement;
  function update() {
    const text = input.value.replace(/\s+/g, ' ').trim();
    preview.textContent = text;
    band.classList.toggle('empty', text === '');
    if (count) count.textContent = text.length + ' / ' + input.maxLength;
    const speed = band.clientWidth / 640 * 60;
    if (speed > 0) preview.style.animationDuration = (preview.offsetWidth / speed).toFixed(2) + 's';
  }
  input.addEventListener('input', update);
  window.addEventListener('resize', update);
  update();
})();
