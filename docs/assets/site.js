// Keep reading and navigation available without JavaScript.
const theme = document.querySelector('#theme')
function syncTheme() {
  const dark = document.documentElement.dataset.theme === 'dark'
  theme.setAttribute('aria-pressed', dark)
  theme.querySelector('use').setAttribute('href', dark ? '#sun' : '#moon')
}
theme.addEventListener('click', () => {
  const root = document.documentElement
  root.dataset.theme = root.dataset.theme === 'dark' ? 'light' : 'dark'
  try { localStorage.setItem('apkstudio-theme', root.dataset.theme) } catch {}
  syncTheme()
})
syncTheme()
theme.hidden = false

const contents = document.querySelector('#contents')
if (contents) {
  const small = matchMedia('(max-width: 900px)')
  const fold = () => { contents.open = !small.matches }
  fold()
  small.addEventListener('change', fold)
  const toc = document.querySelector('#toc')
  const headings = [...document.querySelectorAll('article h2[id]')]
  const links = headings.map(heading => {
    const link = document.createElement('a')
    link.href = '#' + heading.id
    link.textContent = heading.textContent
    toc.append(link)
    return link
  })
  toc.hidden = !links.length
  let current
  function markSection() {
    const active = headings.filter(h => h.getBoundingClientRect().top < 115).length - 1
    if (current === links[active]) return
    current?.removeAttribute('aria-current')
    current = links[active]
    current?.setAttribute('aria-current', 'location')
  }
  markSection()
  addEventListener('scroll', markSection, { passive: true })
}

// Fetch the local index only when the reader opens search. Use the rendered
// heading IDs so a result can link directly to a section of a guide.
const openSearch = document.querySelector('#open-search')
const dialog = document.querySelector('#finder')
const input = dialog.querySelector('input')
const matches = document.querySelector('#matches')
const count = document.querySelector('#count')
let index

function sections(guide) {
  const template = document.createElement('template')
  template.innerHTML = guide.body
  const entries = [{ title: guide.title, url: guide.url, summary: guide.description, text: guide.description }]
  for (const element of template.content.children) {
    if (element.matches('h2[id]')) {
      entries.push({ title: element.textContent, url: guide.url + '#' + element.id,
        parent: guide.title, text: '' })
    } else {
      entries[entries.length - 1].text += ' ' + element.textContent
    }
  }
  return entries
}

function filter() {
  if (!index) return
  const query = input.value.trim().toLowerCase()
  const words = query.split(/\s+/)
  const results = []
  for (const entry of index) {
    const title = entry.title.toLowerCase()
    const text = (entry.parent || '').toLowerCase() + ' ' + entry.text.toLowerCase()
    if (!query && entry.parent) continue
    if (!words.every(word => title.includes(word) || text.includes(word))) continue
    const score = title.startsWith(query) ? 3 : title.includes(query) ? 2 : text.includes(query) ? 1 : 0
    results.push({ entry, score })
  }
  results.sort((a, b) => b.score - a.score)
  matches.replaceChildren()
  for (const { entry } of results) {
    const link = document.createElement('a')
    link.href = entry.url
    link.textContent = entry.title
    const detail = document.createElement('small')
    detail.textContent = entry.parent || entry.summary
    link.append(detail)
    matches.append(link)
  }
  matches.scrollTop = 0
  count.textContent = results.length ? results.length + (results.length === 1 ? ' result' : ' results')
    : 'No matches. Try a file type, tool or menu command.'
}

async function search() {
  dialog.showModal()
  input.select()
  if (!index) {
    count.textContent = 'Loading guides…'
    try {
      const response = await fetch(dialog.dataset.index)
      if (!response.ok) throw new Error()
      index = (await response.json()).flatMap(sections)
    } catch {
      count.textContent = 'Search unavailable. Close search to browse the guides.'
      return
    }
  }
  filter()
}

openSearch.hidden = false
openSearch.addEventListener('click', search)
dialog.querySelector('button').addEventListener('click', () => dialog.close())
matches.addEventListener('click', event => {
  if (event.target.closest('a')) dialog.close()
})
input.addEventListener('input', filter)
dialog.addEventListener('keydown', event => {
  if (event.key === 'Escape') {
    event.preventDefault()
    dialog.close()
  } else if (event.key === 'Enter' && event.target === input) {
    matches.firstElementChild?.click()
  } else if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
    event.preventDefault()
    const down = event.key === 'ArrowDown'
    const item = event.target.closest('a')
    const next = item ? (down ? item.nextElementSibling : item.previousElementSibling)
      : (down ? matches.firstElementChild : matches.lastElementChild)
    const target = next || input
    target.focus()
  }
})
document.addEventListener('keydown', event => {
  if (dialog.open || event.altKey || event.ctrlKey || event.metaKey || event.key !== '/') return
  event.preventDefault()
  search()
})
