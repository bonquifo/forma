"""Generates FORMA's monochrome line icons (24x24, 1.6 px strokes). The UI tints them at runtime."""
import os, sys
OUT = os.path.join(os.path.dirname(__file__), '..', 'resources', 'icons')
S = 'fill="none" stroke="#FFFFFF" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"'
F = 'fill="#FFFFFF" stroke="none"'
def svg(body):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24">{body}</svg>\n'
def p(d, extra=''): return f'<path d="{d}" {S} {extra}/>'
def c(x, y, r, fill=False): return f'<circle cx="{x}" cy="{y}" r="{r}" {F if fill else S}/>'
cube = p('M12 3 20 7.5v9L12 21l-8-4.5v-9z') + p('M4 7.5 12 12l8-4.5M12 12v9')
icons = {
 'undo': p('M9 14 4 9l5-5') + p('M4 9h10.5a5.5 5.5 0 0 1 0 11H11'),
 'redo': p('M15 14l5-5-5-5') + p('M20 9H9.5a5.5 5.5 0 0 0 0 11H13'),
 'select': p('M5.5 3.5 18 10.2l-5.6 1.7-2.7 5.6z'),
 'move': p('M12 3v18M3 12h18') + p('M9 6l3-3 3 3M9 18l3 3 3-3M6 9l-3 3 3 3M18 9l3 3-3 3'),
 'ruler': p('M3.5 15.5 15.5 3.5l5 5-12 12z') + p('M7 12l2 2M10 9l2 2M13 6l2 2'),
 'section': p('M4 4h16v16H4z') + p('M4 11 11 4M4 18 18 4M11 20l9-9M17 20l3-3'),
 'annotate': p('M4 5h16v11H9.5L5 19.5V16H4z'),
 'chevron-down': p('M6.5 9.5 12 15l5.5-5.5'),
 'chevron-right': p('M9.5 6.5 15 12l-5.5 5.5'),
 'chevron-up': p('M6.5 14.5 12 9l5.5 5.5'),
 'chevron-left': p('M14.5 6.5 9 12l5.5 5.5'),
 'layout-single': p('M3.5 5h17v14h-17z'),
 'layout-split': p('M3.5 5h17v14h-17z') + p('M14 5v14'),
 'layout-triple': p('M3.5 5h17v14h-17z') + p('M3.5 12h17M12 12v7'),
 'layout-quad': p('M4 4.5h7v7H4zM13 4.5h7v7h-7zM4 13.5h7v7H4zM13 13.5h7v7h-7z'),
 'search': c(10.5, 10.5, 6.2) + p('M20 20l-5-5'),
 'eye': p('M2.5 12S6 5.8 12 5.8 21.5 12 21.5 12 18 18.2 12 18.2 2.5 12 2.5 12z') + c(12, 12, 2.8),
 'eye-off': p('M2.5 12S6 5.8 12 5.8c1.6 0 3 .4 4.3 1M21.5 12s-3.5 6.2-9.5 6.2c-1.6 0-3-.4-4.3-1') + p('M4 4l16 16'),
 'plus': p('M12 5v14M5 12h14'),
 'minus': p('M5 12h14'),
 'more': c(5.5, 12, 1.5, True) + c(12, 12, 1.5, True) + c(18.5, 12, 1.5, True),
 'structure': cube, 'model': cube, 'lattice': cube, 'orbital': cube,
 'molecule': c(6, 17, 2.3) + c(12, 6.5, 2.3) + c(18, 17, 2.3) + p('M7.2 15 10.8 8.5M13.2 8.5 16.8 15M8.3 17h7.4'),
 'atom': c(12, 12, 2) + p('M12 3.5c4.7 0 8.5 3.8 8.5 8.5S16.7 20.5 12 20.5 3.5 16.7 3.5 12 7.3 3.5 12 3.5z'),
 'atoms': c(12, 12, 6.5),
 'bonds': p('M5.5 18.5 18.5 5.5') + c(5.5, 18.5, 1.4, True) + c(18.5, 5.5, 1.4, True),
 'torsion': p('M4 19c3.5 0 4.5-3 5.5-7s2-7 5.5-7H20') + c(4, 19, 1.3, True) + c(20, 5, 1.3, True),
 'angle': p('M4 19h16M4 19 15 6') + p('M10 19a6 6 0 0 0-1.8-4.3'),
 'plane': p('M7.5 5.5H21l-4.5 13H3z') + p('M8.5 15.5 13 8.5'),
 'cube': p('M4 8.5h11.5V20H4zM8.5 4H20v11.5h-4.5M4 8.5 8.5 4M15.5 8.5 20 4M15.5 20 20 15.5'),
 'guides': p('M12 4v16M4 12h16') + p('M10 6l2-2 2 2M18 10l2 2-2 2'),
 'measurements': p('M4 7v10M20 7v10M4 12h16'),
 'ruler-small': p('M4 7v10M20 7v10M4 12h16'),
 'overlays': p('M12 4 3 8.5 12 13l9-4.5z') + p('M3 12.5 12 17l9-4.5M3 16.5 12 21l9-4.5'),
 'nodes': p('M12 4 3 8.5 12 13l9-4.5z') + p('M3 12.5 12 17l9-4.5'),
 'wavefunction': p('M3 12h3.5l2-5 3 10 3-10 2 5H21'),
 'axes': p('M12 13.5V3.5M12 13.5l-7.5 6M12 13.5l8 4') + p('M10 5.5l2-2 2 2'),
 'note': p('M5 4h14v10.5L14.5 19H5z') + p('M14.5 19v-4.5H19'),
 'volume': cube + c(12, 12, 1.2, True),
 'nucleus': c(9, 10, 3.2) + c(15, 10, 3.2) + c(12, 15.2, 3.2),
 'protein': p('M3.5 8c4-4.5 8.5 4.5 12.5 0 1.5-1.7 3-2.5 4.5-2.5M3.5 16c4-4.5 8.5 4.5 12.5 0 1.5-1.7 3-2.5 4.5-2.5'),
 'group': p('M3.5 6.5h6l2 2h9v10h-17z'),
 'orbit': c(12, 12, 2.2) + p('M5.2 9A7.4 7.4 0 0 1 18.4 8.2M18.8 15a7.4 7.4 0 0 1-13.2.8') + p('M18.9 4.8l-.4 3.5-3.4-.5M5.1 19.2l.4-3.5 3.4.5'),
 'pan': p('M8 12.5V6.8a1.5 1.5 0 0 1 3 0V11M11 10.8V5.5a1.5 1.5 0 0 1 3 0V11M14 10.8V6.5a1.5 1.5 0 0 1 3 0V12M17 10a1.5 1.5 0 0 1 3 0v4.2a6.8 6.8 0 0 1-6.8 6.8h-1.4a6 6 0 0 1-4.7-2.3L4.2 15.6a1.6 1.6 0 0 1 2.5-2L8 15'),
 'zoom': c(10.5, 10.5, 6.2) + p('M20 20l-5-5'),
 'fit': p('M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5'),
 'home': p('M3.5 11.5 12 4l8.5 7.5') + p('M6 9.5V20h4.5v-5.5h3V20H18V9.5'),
 'box3d': cube,
 'sun': c(12, 12, 4) + p('M12 2.5v2M12 19.5v2M2.5 12h2M19.5 12h2M5.3 5.3l1.4 1.4M17.3 17.3l1.4 1.4M5.3 18.7l1.4-1.4M17.3 6.7l1.4-1.4'),
 'sampling': ''.join(c(x, y, 1.1, True) for x in (6, 12, 18) for y in (6, 12, 18)),
 'sliders': p('M4 7h9M17 7h3M4 17h3M11 17h9') + c(15, 7, 2) + c(9, 17, 2),
 'close': p('M6 6l12 12M18 6 6 18'),
 'check': p('M5 12.5l4.5 4.5L19 7.5'),
 'warning': p('M12 4 2.8 19.5h18.4z') + p('M12 10v4.5') + c(12, 17, 0.9, True),
 'info': c(12, 12, 8.5) + p('M12 11v5.5') + c(12, 7.8, 0.9, True),
 'error': c(12, 12, 8.5) + p('M9 9l6 6M15 9l-6 6'),
 'gear': c(12, 12, 3) + p('M12 2.8v2.6M12 18.6v2.6M2.8 12h2.6M18.6 12h2.6M5.5 5.5l1.8 1.8M16.7 16.7l1.8 1.8M5.5 18.5l1.8-1.8M16.7 7.3l1.8-1.8'),
 'export': p('M12 15V3.5M7.5 8 12 3.5 16.5 8') + p('M4.5 13v7h15v-7'),
 'import': p('M12 3.5V15M7.5 10.5 12 15l4.5-4.5') + p('M4.5 13v7h15v-7'),
 'image': p('M3.5 5h17v14h-17z') + p('M3.5 16l5-5 4 4 3-3 5 5') + c(15.5, 9, 1.4),
 'file': p('M6 3.5h8l4 4v13H6z') + p('M14 3.5v4h4'),
 'folder': p('M3.5 6.5h6l2 2h9v10h-17z'),
 'save': p('M5 4h11l3 3v13H5z') + p('M8 4v5h7V4M8 20v-6h8v6'),
 'command': p('M9 9V6.5A2.5 2.5 0 1 0 6.5 9H9zm0 0h6m-6 0v6m6-6V6.5A2.5 2.5 0 1 1 17.5 9H15zm0 0v6m0 0h-6m6 0v2.5a2.5 2.5 0 1 0 2.5-2.5H15zm-6 0v2.5A2.5 2.5 0 1 1 6.5 15H9z'),
 'keyboard': p('M3 6.5h18v11H3z') + p('M6.5 10h1M10 10h1M13.5 10h1M17 10h1M7.5 14h9'),
 'flask': p('M9.5 3.5h5M10.5 3.5v6L5 19a1.2 1.2 0 0 0 1 1.5h12a1.2 1.2 0 0 0 1-1.5l-5.5-9.5v-6') + p('M7.5 15h9'),
 'crystal': p('M12 3 19 8.5 12 21 5 8.5z') + p('M5 8.5h14M9 8.5 12 21l3-12.5'),
 'clock': c(12, 12, 8.5) + p('M12 7.5V12l3 2'),
 'layers': p('M12 4 3 8.5 12 13l9-4.5z') + p('M3 12.5 12 17l9-4.5'),
 'lock': p('M6 11h12v9H6z') + p('M8.5 11V8a3.5 3.5 0 0 1 7 0v3'),
 'unlock': p('M6 11h12v9H6z') + p('M8.5 11V8a3.5 3.5 0 0 1 6.8-1.2'),
 'play': p('M8 5.5v13l10-6.5z'),
 'stop': p('M7 7h10v10H7z'),
 'refresh': p('M19.5 12a7.5 7.5 0 1 1-2.2-5.3M19.5 4.5v4h-4'),
 'arrow-up': p('M12 19V5M6.5 10.5 12 5l5.5 5.5'),
 'arrow-down': p('M12 5v14M6.5 13.5 12 19l5.5-5.5'),
 'compare': p('M4 5h7v14H4zM13 5h7v14h-7z') + p('M7.5 9v6M16.5 9v6'),
 'ghost': p('M6 20V10a6 6 0 0 1 12 0v10l-2-1.5-2 1.5-2-1.5-2 1.5-2-1.5z') + c(10, 10.5, 0.9, True) + c(14, 10.5, 0.9, True),
 'drill': p('M12 4v12M7.5 11.5 12 16l4.5-4.5') + p('M5 20h14'),
 'breadcrumb': p('M9.5 6.5 15 12l-5.5 5.5'),
 'dot': c(12, 12, 4, True),
 'relax': p('M3 15c3 0 3-6 6-6s3 6 6 6 3-6 6-6'),
 'hydrogen': c(12, 12, 6.5) + p('M9.5 8.5v7M14.5 8.5v7M9.5 12h5'),
 'validate': p('M12 3.5 19.5 6.5v5c0 4.5-3.2 8-7.5 9-4.3-1-7.5-4.5-7.5-9v-5z') + p('M8.5 12l2.5 2.5 4.5-5'),
 'crop': p('M7 3v14h14M3 7h14v14'),
 'fullscreen': p('M4 9V4h5M15 4h5v5M20 15v5h-5M9 20H4v-5'),
 'panel': p('M3.5 5h17v14h-17z') + p('M9 5v14M15 5v14'),
 'contrast': c(12, 12, 8.5) + '<path d="M12 3.5a8.5 8.5 0 0 1 0 17z" fill="#FFFFFF" stroke="none"/>',
 'motion': p('M4 12h10M4 8h6M4 16h6') + p('M15 7l5 5-5 5'),
 'grid': p('M4 4h16v16H4zM4 9.3h16M4 14.7h16M9.3 4v16M14.7 4v16'),
 'label': p('M4 8.5 9 3.5h11v11l-5 5z') + c(14.5, 9, 1.4),
 'background': p('M3.5 5h17v14h-17z') + p('M3.5 15c4-3 8-3 17-1'),
}
logo = ('<path d="M5 3h15l-2.4 3.6H8.8V10h8.4l-2.4 3.6H8.8V21H5z" fill="#FFFFFF" stroke="none"/>')
icons['f-mark'] = logo
app_icon = ('<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256">'
            '<rect x="8" y="8" width="240" height="240" rx="52" fill="#191C21"/>'
            '<rect x="8.5" y="8.5" width="239" height="239" rx="51.5" fill="none" stroke="#393E47" stroke-width="3"/>'
            '<path d="M76 56h118l-19 28H107v26h66l-19 28h-47v62H76z" fill="#9BADFF"/></svg>\n')
os.makedirs(OUT, exist_ok=True)
for name, body in icons.items():
    with open(os.path.join(OUT, name + '.svg'), 'w', newline='\n') as f:
        f.write(svg(body))
with open(os.path.join(OUT, 'forma-app.svg'), 'w', newline='\n') as f:
    f.write(app_icon)
print(len(icons) + 1, 'icons written to', os.path.abspath(OUT))
