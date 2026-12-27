// Copy buttons, language tabs and the marked entry of a tutorial's contents.
for (const button of document.querySelectorAll('.copy'))
    button.onclick = async () => {
        const code = button.closest('.code').querySelector('code'); // a terminal copies its commands alone
        await navigator.clipboard.writeText(code.dataset.copy ?? code.textContent);
        button.textContent = 'Copied';
        setTimeout(() => { button.textContent = 'Copy'; }, 1400);
    };

for (const group of document.querySelectorAll('.tabbed')) {
    const buttons = [...group.querySelectorAll('.tabs button')], panels = [...group.querySelectorAll('.panel')];
    buttons.forEach((button, i) => {
        button.onclick = () => buttons.forEach((other, j) => {
            other.setAttribute('aria-selected', String(i === j));
            panels[j].hidden = i !== j;
        });
    });
}

const links = [...document.querySelectorAll('.doc aside a[href^="#"]')];
if (links.length) {
    const sections = links.map(link => document.querySelector(link.getAttribute('href')));
    const mark = () => {
        let at = 0;
        sections.forEach((section, i) => { if (section.getBoundingClientRect().top < 160) at = i; });
        links.forEach((link, i) => link.classList.toggle('on', i === at));
    };
    addEventListener('scroll', mark, { passive: true });
    mark();
}
