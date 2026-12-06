// Novgorod in the browser: preparing image uploads, quoting,
// image expansion and post previews. The forum works without it, except
// for attaching images.
(() => {
  'use strict';

  const MAX_IMAGE_BYTES = 1800000;

  function encode(file) {
    const mime = { 'image/png': 'png', 'image/jpeg': 'jpeg' }[file.type];
    if (!mime) throw new Error('Choose a JPEG or PNG file.');
    if (file.size > MAX_IMAGE_BYTES) throw new Error('That image exceeds the 1.8 MB upload limit.');
    return new Promise((resolve, reject) => {
      const reader = new FileReader();
      reader.onload = () => {
        const url = reader.result;
        resolve({ mime, img: url.slice(url.indexOf(',') + 1), imgw: '', imgh: '' });
      };
      reader.onerror = () => reject(new Error('That file could not be read.'));
      reader.readAsDataURL(file);
    });
  }

  function setFields(form, values) {
    for (const name of ['mime', 'imgw', 'imgh', 'img']) {
      const input = form.elements.namedItem(name);
      if (input) input.value = values ? String(values[name]) : '';
    }
  }

  function setupForm(form) {
    const file = form.querySelector('input[data-image]');
    const status = form.querySelector('[data-status]');
    const button = form.querySelector('button[type=submit]');
    const text = form.querySelector('textarea');
    const say = (message, bad) => {
      if (!status) return;
      status.textContent = message;
      status.classList.toggle('bad', !!bad);
    };
    if (file) {
      file.addEventListener('change', () => {
        const f = file.files[0];
        if (f) say(`${f.name}: ${Math.round(f.size / 1024)} KiB, uploaded as-is.`);
      });
    }
    form.addEventListener('submit', async (event) => {
      if (form.dataset.ready === '1') return;
      event.preventDefault();
      if (button.disabled) return;
      const f = file && file.files[0];
      button.disabled = true;
      try {
        if (f) {
          say('Reading the image…');
          setFields(form, await encode(f));
        } else {
          setFields(form, null);
        }
        say('Posting…');
        form.dataset.ready = '1';
        HTMLFormElement.prototype.submit.call(form);
      } catch (err) {
        say(err.message || String(err), true);
        button.disabled = false;
      }
    });
    if (text) {
      text.addEventListener('keydown', (event) => {
        if (event.key === 'Enter' && (event.ctrlKey || event.metaKey)) {
          event.preventDefault();
          form.requestSubmit ? form.requestSubmit() : button.click();
        }
      });
    }
    // coming back with the browser's back button
    window.addEventListener('pageshow', () => {
      form.dataset.ready = '';
      button.disabled = false;
    });
  }

  function replyForm() {
    const form = document.querySelector('form.post-form');
    if (!form) return null;
    const thread = form.elements.namedItem('thread');
    return thread && thread.value !== '0' ? form : null;
  }

  function quote(no) {
    const form = replyForm();
    if (!form) return false;
    const text = form.querySelector('textarea');
    const insert = `>>${no}\n`;
    const at = text.selectionStart ?? text.value.length;
    const before = text.value.slice(0, at);
    const pad = before && !before.endsWith('\n') ? '\n' : '';
    text.value = before + pad + insert + text.value.slice(text.selectionEnd ?? at);
    const caret = (before + pad + insert).length;
    text.focus();
    text.setSelectionRange(caret, caret);
    return true;
  }

  function toggleImage(link) {
    const img = link.querySelector('img');
    if (!img) return;
    if (!link.dataset.thumb) {
      link.dataset.thumb = img.getAttribute('src');
      link.dataset.tw = img.getAttribute('width');
      link.dataset.th = img.getAttribute('height');
    }
    const expanded = link.classList.toggle('expanded');
    if (expanded) {
      img.src = link.getAttribute('href');
      img.width = Number(link.dataset.w);
      img.height = Number(link.dataset.h);
    } else {
      img.src = link.dataset.thumb;
      img.width = Number(link.dataset.tw);
      img.height = Number(link.dataset.th);
    }
  }

  let preview = null;
  function showPreview(link, event) {
    hidePreview();
    const post = document.getElementById(`p${link.dataset.ref}`);
    if (!post || post.contains(link)) return;
    preview = post.cloneNode(true);
    preview.removeAttribute('id');
    preview.classList.add('preview');
    document.body.appendChild(preview);
    const pad = 12;
    const width = Math.min(preview.offsetWidth, window.innerWidth - 2 * pad);
    let x = event.clientX + pad;
    if (x + width > window.innerWidth - pad) x = Math.max(pad, window.innerWidth - width - pad);
    let y = event.clientY + pad;
    if (y + preview.offsetHeight > window.innerHeight - pad) y = Math.max(pad, event.clientY - preview.offsetHeight - pad);
    preview.style.left = `${x + window.scrollX}px`;
    preview.style.top = `${y + window.scrollY}px`;
  }
  function hidePreview() {
    if (preview) { preview.remove(); preview = null; }
  }

  document.addEventListener('click', (event) => {
    const target = event.target.closest('a, .spoiler');
    if (!target) return;
    if (target.matches('a.quote-me') && quote(target.dataset.quote)) {
      event.preventDefault();
    } else if (target.matches('a[data-expand]') && !event.ctrlKey && !event.metaKey && !event.shiftKey) {
      event.preventDefault();
      toggleImage(target);
    } else if (target.matches('a[data-back]') && history.length > 1) {
      event.preventDefault();
      history.back();
    } else if (target.matches('.spoiler')) {
      target.classList.toggle('shown');
    }
  });
  document.addEventListener('mouseover', (event) => {
    const link = event.target.closest('a.ref[data-ref]');
    if (link) showPreview(link, event);
  });
  document.addEventListener('mouseout', (event) => {
    if (event.target.closest('a.ref[data-ref]')) hidePreview();
  });

  document.querySelectorAll('form.post-form').forEach(setupForm);
  // /c/res/1#q12 from a board page: quote post 12
  const wanted = /^#q(\d+)$/.exec(location.hash);
  if (wanted) {
    const post = document.getElementById(`p${wanted[1]}`);
    if (post) post.scrollIntoView();
    quote(wanted[1]);
  }
  const target = /^#p(\d+)$/.exec(location.hash);
  if (target) {
    const post = document.getElementById(`p${target[1]}`);
    if (post) post.classList.add('target');
  }
})();
