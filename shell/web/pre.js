// Runs inside tracker.js before main(). /pt is kept in IndexedDB across reloads: read it first,
// then autoPersist writes every change back.
Module['preRun'] = Module['preRun'] || [];
if (typeof Module['preRun'] === 'function') Module['preRun'] = [Module['preRun']];
Module['preRun'].push(function () {
  FS.mkdir('/pt');
  FS.mount(IDBFS, { autoPersist: true }, '/pt');
  addRunDependency('pt-idbfs');
  FS.syncfs(true, function (err) {
    if (err) console.warn('saved files could not be read: ' + err);
    removeRunDependency('pt-idbfs');
  });
});
