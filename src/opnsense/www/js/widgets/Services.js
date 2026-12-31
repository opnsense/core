/*
 * Copyright (C) 2024 Deciso B.V.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * 1. Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
 * INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY
 * AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 * AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY,
 * OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 */

export default class Services extends BaseTableWidget {
    constructor() {
        super();
        this.locked = false;
    }

    getGridOptions() {
        return {
            // trigger overflow-y:scroll after 650px height
            sizeToContent: 650,
        }
    }

    getMarkup() {
        return $(`<div id="services-container" style="display: grid; grid-template-columns: repeat(auto-fit, minmax(200px, 1fr));"></div>`);
    }

    serviceControl(slots, status) {
        // every tile always renders both slots; an unavailable action is shown
        // as a disabled ghost icon so start/stop and restart keep their places
        return slots.map((slot) => slot.disabled
            ? `<span class="srv_status_ghost text-muted"
                      style="cursor: not-allowed"
                      title="${slot.title}" data-toggle="tooltip">
                <i class="fa fa-fw fa-${slot.icon}"></i>
            </span>`
            : `<span data-service_action="${slot.action}" data-service="${slot.id}"
                  class="srv_status_act2 text-${status}"
                  style="cursor: pointer"
                  title="${slot.title}" data-toggle="tooltip">
                <i class="fa fa-fw fa-${slot.icon}"></i>
            </span>`
        ).join('');
    }

    async updateServices() {
        const data = await this.ajaxCall(`/api/core/service/${'search'}`);

        if (!data || !data.rows || data.rows.length === 0) {
            this.displayError(this.translations.noservices);
            return;
        }

        $('[data-toggle="tooltip"]').tooltip('hide');

        const $container = $('#services-container');
        $container.empty();

        data.rows.sort((a, b) => a.description.localeCompare(b.description));

        for (const service of data.rows) {
            // always render both slots so every tile keeps the same layout:
            // slot 1 = start/stop (ghost when locked), slot 2 = restart (ghost when stopped)
            let slots = [];
            if (service.locked) {
                slots.push({ disabled: true, icon: 'stop', title: this.translations.stop });
                slots.push({ action: 'restart', id: service.id, title: this.translations.restart, icon: 'refresh' });
            } else if (service.running) {
                slots.push({ action: 'stop', id: service.id, title: this.translations.stop_hint ?? this.translations.stop, icon: 'stop' });
                slots.push({ action: 'restart', id: service.id, title: this.translations.restart, icon: 'refresh' });
            } else {
                slots.push({ action: 'start', id: service.id, title: this.translations.start_hint ?? this.translations.start, icon: 'play' });
                slots.push({ disabled: true, icon: 'refresh', title: this.translations.restart });
            }

            let statusColor = service.running ? 'success' : 'danger';
            let statusTitle = service.running ? this.translations.running : this.translations.stopped;

            let $tile = $(`
                <div class="flextable-row" style="padding: 0 10px 0 10px;"><div class="service-tile" style="display: flex; align-items: center; min-width: 0; grid-column: -2 / -1;">
                    ${this.serviceControl(slots, statusColor)}
                    <div style="
                        padding: 4px;
                        white-space: nowrap;
                        font-weight: 500;
                        overflow: hidden;
                        text-overflow: ellipsis;
                        width: 100%;
                        text-align: left;
                    " title="${service.description} (${statusTitle})" data-toggle="tooltip">${service.description}</div>
                </div></div>
            `);

            $container.append($tile);
        }

        $('.srv_status_act2').on('click', async (event) => {
            this.locked = true;
            event.preventDefault();
            event.currentTarget.blur();
            let $elem = $(event.currentTarget);
            let $icon = $elem.children(0);
            this.startCommandTransition($elem.data('service'), $icon);
            const result = await this.ajaxCall(`/api/core/service/${$elem.data('service_action')}/${$elem.data('service')}`, {}, 'POST');
            await this.endCommandTransition($elem.data('service'), $icon, true, false);
            await this.updateServices();
            this.locked = false;
        });
    }

    async onWidgetTick() {
        if (!this.locked) {
            await this.updateServices();
        }
    }

    displayError(message) {
        const $error = $(`<div class="error-message" style="width: 100%; text-align: center; padding: 10px;"><a href="/ui/core/service">${message}</a></div>`);
        $('#services-container').empty().append($error);
    }
}
