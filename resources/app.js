(function () {
    const $ = (selector, root) => (root || document).querySelector(selector);
    const $$ = (selector, root) => Array.from((root || document).querySelectorAll(selector));
    const body = document.body;

    function poll(url, interval, handle) {
        let timer = 0;
        const tick = () => fetch(url, { cache: 'no-store' })
            .then(response => response.text())
            .then(text => { if (handle(text) === false) { clearInterval(timer); } })
            .catch(() => {});
        tick();
        timer = setInterval(tick, interval);
    }

    if (body.dataset.status) {
        poll(body.dataset.status, 3000, text => {
            const status = JSON.parse(text);
            for (const key of Object.keys(status)) {
                const el = document.getElementById(key);
                if (el) {
                    (el.querySelector('a') || el).textContent = status[key];
                }
            }
            return status.stop != 1;
        });
    }

    if (body.dataset.duo) {
        poll(body.dataset.duo, 2000, text => {
            if (text !== '1' && text !== '0') {
                return true;
            }
            const result = $('#duoresult');
            const label = body.dataset.duoLabel;
            if (text === '1') {
                result.textContent = label + ' approved, redirecting...';
                setTimeout(() => {
                    const type = body.dataset.duoType;
                    if (type === '1') {
                        window.open(body.dataset.duoOpen);
                    }
                    if (type === '0' || type === '1') {
                        location.href = '/';
                    } else {
                        $('#frmrepost').submit();
                    }
                }, 2000);
            } else {
                result.textContent = label + ' failed, refresh to retry';
            }
            return false;
        });
    }

    const wizard = $('[data-wizard]');
    if (wizard) {
        let step = 1;
        const show = () => {
            $$('[data-step]', wizard).forEach(section => { section.hidden = Number(section.dataset.step) !== step; });
            $$('.steps li', wizard).forEach((item, index) => {
                if (index + 1 === step) {
                    item.setAttribute('aria-current', 'step');
                } else {
                    item.removeAttribute('aria-current');
                }
                item.classList.toggle('done', index + 1 < step);
            });
        };
        wizard.addEventListener('click', event => {
            if (event.target.closest('[data-next]')) {
                if (step === 2 && !$('#inputssid').value.trim()) {
                    alert('Choose a network or enter its name first');
                    return;
                }
                step = Math.min(3, step + 1);
                show();
            }
            if (event.target.closest('[data-back]')) {
                step = Math.max(1, step - 1);
                show();
            }
        });
        show();
    }

    const aplist = $('#aplist');
    if (aplist) {
        poll('/ssidlist', 3000, html => { aplist.innerHTML = html; });
    }

    const hassCheckbox = $('input[type=checkbox].chkHass');
    const hassTopic = $('input[type=text].chkHass');
    if (hassCheckbox && hassTopic) {
        hassCheckbox.addEventListener('change', () => {
            if (hassCheckbox.checked) {
                if (!hassTopic.value) {
                    hassTopic.value = 'homeassistant';
                }
            } else {
                hassTopic.value = '';
            }
        });
        hassTopic.addEventListener('input', () => { hassCheckbox.checked = hassTopic.value.length > 0; });
    }

    const phy = $('select[name=NWCUSTPHY]');
    if (phy) {
        const show = (className, visible) => $$('.' + className).forEach(el => { (el.closest('tr') || el).hidden = !visible; });
        const apply = () => {
            const value = Number(phy.value);
            show('internalopt', value >= 4 && value <= 9);
            show('externalopt', value >= 1 && value <= 3);
        };
        phy.addEventListener('change', apply);
        apply();
    }

    const mfa = $('select.mfa');
    if (mfa) {
        const apply = () => {
            $('#totpena').value = mfa.value === 'totp' ? '1' : '0';
            $('#duoena').value = mfa.value === 'duo' ? '1' : '0';
            $$('.mfa-totp').forEach(el => { (el.closest('tr') || el).hidden = mfa.value !== 'totp'; });
            $$('.mfa-duo').forEach(el => { (el.closest('tr') || el).hidden = mfa.value !== 'duo'; });
        };
        mfa.addEventListener('change', apply);
        apply();
    }

    const credentials = $('#credfrm');
    if (credentials) {
        credentials.addEventListener('submit', event => {
            const user = $('#inputuser').value;
            const pass = $('#inputpass').value;
            const pass2 = $('#inputpass2').value;
            if (user === '#' || user === '') {
                return;
            }
            const printable = /^[ -~]*$/;
            let message = '';
            if (pass !== pass2) {
                message = 'Passwords do not match';
            } else if (!printable.test(user) || !printable.test(pass)) {
                message = 'Only non unicode characters are allowed in username and password';
            }
            if (message) {
                alert(message);
                event.preventDefault();
            }
        });
    }

    $$('form[data-confirm]').forEach(form => form.addEventListener('submit', event => {
        const compare = form.dataset.sameAs;
        if (compare && form.dataset.sameBuild === '1' && $('#currentver').textContent === $('#' + compare).textContent) {
            alert('You are already on this version, build and build type');
            event.preventDefault();
            return;
        }
        if (!confirm(form.dataset.confirm)) {
            event.preventDefault();
        }
    }));

    const upload = $('form[data-upload]');
    if (upload) {
        const status = $('#uploadstatus');
        const bar = $('#uploadprogress');
        const setBusy = busy => {
            ['autoupdform', 'manualtitle', 'rebootform', 'upform', 'gitdiv'].forEach(id => {
                const el = document.getElementById(id);
                if (el) {
                    el.hidden = busy;
                }
            });
            $('#msgdiv').hidden = !busy;
        };
        const fail = message => {
            setBusy(false);
            alert(message);
        };
        const waitForRestart = () => {
            bar.hidden = true;
            status.textContent = 'Update uploaded, rebooting. You will be forwarded automatically.';
            setTimeout(() => poll('/', 2000, () => {
                location.href = '/';
                return false;
            }), 5000);
            setTimeout(() => {
                status.textContent = 'Nuki Hub has not come back yet, try opening it manually.';
            }, 120000);
        };

        upload.addEventListener('submit', event => {
            event.preventDefault();
            const file = $('input[type=file]', upload).files[0];
            if (!file) {
                alert('Choose a file first');
                return;
            }
            const min = Number(upload.dataset.minSize || 0);
            const max = Number(upload.dataset.maxSize || Infinity);
            if (file.size < min || file.size > max) {
                alert(upload.dataset.sizeError);
                return;
            }

            setBusy(true);
            let sent = false;
            const request = new XMLHttpRequest();
            request.open('POST', upload.getAttribute('action'));
            request.upload.onprogress = progress => {
                if (progress.lengthComputable) {
                    const percent = Math.round(progress.loaded * 100 / progress.total);
                    bar.value = percent;
                    status.textContent = 'Uploading: ' + percent + '%';
                }
            };
            request.upload.onload = () => {
                sent = true;
                bar.value = 100;
                status.textContent = 'Upload complete, verifying the update...';
            };
            request.onload = () => {
                if (request.status === 200) {
                    waitForRestart();
                } else {
                    fail(request.responseText || 'Update failed');
                }
            };
            // The device restarting can cut the connection before the response arrives.
            request.onerror = () => {
                if (sent) {
                    waitForRestart();
                } else {
                    fail('Upload failed, connection lost');
                }
            };
            request.send(new FormData(upload));
        });
    }

    $$('input[type=file][data-fill]').forEach(input => input.addEventListener('change', () => {
        if (!input.files.length) {
            return;
        }
        const reader = new FileReader();
        reader.onload = event => {
            const target = $(input.dataset.fill);
            target.value = event.target.result;
            target.dispatchEvent(new Event('input'));
        };
        reader.readAsText(input.files[0]);
    }));

    const importJson = $('#importjson');
    if (importJson) {
        importJson.addEventListener('input', () => {
            let config = {};
            try {
                config = JSON.parse(importJson.value) || {};
            } catch (error) {
                config = {};
            }
            $$('[data-import-key]', importJson.form).forEach(field => {
                const key = field.dataset.importKey;
                const dhcp = key == 'ipaddr' && 'dhcpena' in config && config.dhcpena != '0';
                const value = dhcp ? 'DHCP' : config[key];
                field.placeholder = value ? 'In the file: ' + value : '';
            });
        });
    }

    const gpioOptions = $('#gpiooptions');
    if (gpioOptions) {
        $$('select.gpioselect').forEach(select => {
            select.innerHTML = gpioOptions.innerHTML;
            select.value = select.dataset.value;
            if (select.value == 21) {
                select.disabled = true;
            }
        });
    }

    function copyRedacted(source) {
        const clone = source.cloneNode(true);
        $$('.redact', clone).forEach(el => { el.textContent = '***'; });
        const text = clone.textContent;
        if (navigator.clipboard && window.isSecureContext) {
            navigator.clipboard.writeText(text);
            return;
        }
        const area = document.createElement('textarea');
        area.value = text;
        area.style.position = 'fixed';
        area.style.left = '-9999px';
        document.body.append(area);
        area.select();
        try {
            document.execCommand('copy');
        } finally {
            area.remove();
        }
    }

    document.addEventListener('click', event => {
        const ssid = event.target.closest('tr[data-ssid]');
        if (ssid) {
            $('#inputssid').value = ssid.dataset.ssid;
        }

        const setValue = event.target.closest('[data-set-value]');
        if (setValue) {
            const field = document.getElementsByName(setValue.dataset.setValue)[0];
            field.value = setValue.dataset.value;
            field.focus();
        }

        const generate = event.target.closest('[data-gen]');
        if (generate) {
            const field = document.getElementsByName(generate.dataset.gen)[0];
            field.type = 'text';
            field.value = generate.dataset.value;
            generate.closest('tr').hidden = true;
        }

        const check = event.target.closest('[data-check]');
        if (check) {
            $$('input[type=checkbox].' + check.dataset.check).forEach(box => { box.checked = check.dataset.value === '1'; });
        }

        const toggle = event.target.closest('[data-toggle]');
        if (toggle) {
            event.preventDefault();
            const target = $(toggle.dataset.toggle);
            target.hidden = !target.hidden;
        }

        const copy = event.target.closest('[data-copy]');
        if (copy) {
            copyRedacted($(copy.dataset.copy));
        }

        if (event.target.closest('[data-led-check]')) {
            fetch('/get?page=ledcheck&LEDORDER=' + $('select[name=LEDORDER]').value, { cache: 'no-store' });
        }

        const redirect = event.target.closest('[data-redirect-after]');
        if (redirect) {
            setTimeout(() => { location.href = redirect.dataset.redirectAfter; }, 1000);
        }
    });
})();
