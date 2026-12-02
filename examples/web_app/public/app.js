// Asks the server for a greeting and shows it. Scripts go in files of their own, as the app's
// security headers allow no script written inside a page.
fetch('/api/hello')
  .then(r => r.json())
  .then(g => { document.getElementById('greeting').textContent = g.text + ' Visit ' + g.visits + '.' })
