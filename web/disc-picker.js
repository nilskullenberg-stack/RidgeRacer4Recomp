// Called from EM_ASYNC_JS. Keep the files local and preserve CUE-relative names.
function pickDisc(retry) {
  return new Promise(resolve => {
    const overlay = document.createElement('div');
    overlay.style.cssText = 'position:fixed;inset:0;z-index:2147483647;background:#101726f5;color:white;display:grid;place-content:center;padding:24px;font:16px system-ui';
    const label = document.createElement('label');
    label.textContent = 'Select one CUE file and all its BIN tracks together.';
    const input = document.createElement('input');
    input.type = 'file';
    input.accept = '.bin,.cue';
    input.multiple = true;
    input.style.cssText = 'display:block;margin:20px 0;font:inherit';
    const status = document.createElement('div');
    status.setAttribute('role', 'status');
    status.textContent = retry ? 'Unable to open that disc. Please try again.' : '';
    label.append(input);
    overlay.append(label, status);
    document.body.append(overlay);
    input.focus();

    input.onchange = async () => {
      const files = Array.from(input.files);
      const cues = files.filter(f => /\.cue$/i.test(f.name));
      const bins = files.filter(f => /\.bin$/i.test(f.name));
      input.value = '';
      if (cues.length !== 1 || !bins.length || bins.length + 1 !== files.length ||
          files.some(f => /[\\/]/.test(f.name) || !f.size) ||
          new Set(files.map(f => f.name.toLowerCase())).size !== files.length) {
        status.textContent = 'Choose one nonempty CUE and its BIN files with unique names.';
        return;
      }
      input.disabled = true;
      try {
        const cue = await cues[0].text();
        const tracks = Array.from(cue.matchAll(/^\s*FILE\s+(?:"([^"]+)"|(\S+))/gim),
                                  m => m[1] || m[2]);
        if (!tracks.length || tracks.some(name =>
            !bins.some(f => f.name.toLowerCase() === name.toLowerCase()))) {
          throw new Error('Select every BIN named in the CUE.');
        }
        FS.mkdirTree('/disc');
        for (const name of FS.readdir('/disc')) {
          if (name !== '.' && name !== '..') FS.unlink('/disc/' + name);
        }
        for (const file of files) {
          status.textContent = 'Loading ' + file.name;
          const bytes = new Uint8Array(await file.arrayBuffer());
          FS.writeFile('/disc/' + file.name, bytes, {canOwn: true});
        }
        overlay.remove();
        resolve('/disc/' + cues[0].name);
      } catch (error) {
        status.textContent = error.message || 'Unable to read the files. Please try again.';
        input.disabled = false;
      }
    };
  });
}
