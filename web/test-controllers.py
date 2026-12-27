"""Controller routing and menu tests with two synthetic standard gamepads."""
from pathlib import Path
from shutil import which

from playwright.sync_api import sync_playwright


def check(page):
    errors = []
    page.on('pageerror', lambda error: errors.append(str(error)))
    web = Path(__file__).parent
    code = '\n'.join((web / name).read_text() for name in ['performance.js', 'disc-picker.js'])
    html = (web / 'shell.html').read_text().replace('{{{ SCRIPT }}}', '<script>' + code + '</script>')
    page.route('http://localhost/**', lambda route: route.fulfill(body=html, content_type='text/html'))
    page.set_default_timeout(8000)
    page.add_init_script("""
    window.buzzes = [];
    window.makePad = (index,id) => ({index, id, connected:true, mapping:'standard',
        buttons:Array.from({length:16}, () => ({pressed:false})), axes:[0,0],
        vibrationActuator: {playEffect(type,options) { buzzes.push([index,type,options.duration]); return Promise.resolve('complete'); }}
    });
    window.pads = [makePad(0, 'Road'), makePad(1, 'Track')];
    navigator.getGamepads = () => pads;
    """)

    def read():
        return page.evaluate('[65535 ^ Module.readPads(), 65535 ^ Module.secondPad]')

    def change(id_, value):
        page.locator('#' + id_).fill(str(value))

    def press(n, down=True):
        page.evaluate('([n,down]) => { pads[1].buttons[n].pressed = down; }', [n, down])
        page.evaluate('() => new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(()=>r())))')

    page.goto('http://localhost/')
    page.click('#controls')
    page.select_option('#players', 'pads')
    page.click('#padSetup > summary')
    page.select_option('#padDevice','1')
    page.wait_for_function("padStatus.textContent.includes('P1 · Pad 2')")
    page.select_option('#padProfile','2')
    page.select_option('#padStyle','xbox')
    change('padDead', 20)
    change('padGain', 200)
    page.check('#padBuzz')
    page.click('#padTest')
    assert page.evaluate('buzzes') == [[1,'dual-rumble',180]]
    page.click('#padSetup details > summary')
    cross = page.locator('#padBindings label').filter(has_text='Accelerate').locator('select')
    brake = page.locator('#padBindings label').filter(has_text='Brake').locator('select')
    assert cross.evaluate('s => s.selectedOptions[0].text') == 'A'
    cross.select_option('2')
    assert brake.input_value() == '0'
    assert page.evaluate('panel.scrollWidth <= panel.clientWidth')
    page.evaluate('pads[1].axes[0] = .4')
    press(2)
    page.wait_for_function("padLive.textContent.includes('Accelerate') && padLive.textContent.includes('Right')")
    assert read() == [0,0]
    page.click('#splitPreset')
    assert page.evaluate('Module.videoScale()') == 1
    page.click('#done')
    assert read() == [0x4020,0]
    press(4)
    assert read() == [0x4420,0]
    assert read() == [0x4420,0]
    assert page.evaluate('buzzes') == [[1,'dual-rumble',180],[1,'dual-rumble',60]]
    page.reload()
    page.evaluate('pads[0].buttons[0].pressed = pads[1].buttons[0].pressed = true')
    assert read() == [0x8000,0x4000]
    page.evaluate('pads[1] = null')
    assert read() == [0,0x4000]
    page.evaluate('pads[1] = makePad(1, "Track")')
    press(2)
    assert read() == [0x4000,0x4000]
    press(2,False)
    page.evaluate('pads[0].buttons[0].pressed = false')
    page.click('#controls')
    page.click('#padSetup > summary')
    assert page.locator('#padGain').input_value() == '200'
    assert page.locator('#padStyle').input_value() == 'xbox'
    page.check('#padNav')
    page.click('#done')
    press(10)
    press(11)
    assert read() == [0,0]
    page.wait_for_selector('#panel')
    press(10,False)
    press(11,False)
    press(13)
    press(13,False)
    page.wait_for_function('document.activeElement.id === "videoTab"')
    press(0)
    page.wait_for_selector('#videoPage')
    press(0,False)
    press(1)
    page.wait_for_selector('#panel', state='hidden')
    assert not errors, errors
    print('Controller profiles, remapping, vibration, ports, menu navigation and split-screen settings passed.')


if __name__ == '__main__':
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(executable_path=which('chromium'))
        check(browser.new_page(viewport={'width':375, 'height':720}))
        browser.close()
