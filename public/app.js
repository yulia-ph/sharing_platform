// ============ Screen switching ============

function showLogin() {
    document.getElementById('login-screen').classList.add('active');
    document.getElementById('register-screen').classList.remove('active');
    clearMessage('login-message');
    clearMessage('register-message');
}

function showRegister() {
    document.getElementById('register-screen').classList.add('active');
    document.getElementById('login-screen').classList.remove('active');
    clearMessage('login-message');
    clearMessage('register-message');
}

// ============ Messages ============

function showError(elementId, text) {
    const el = document.getElementById(elementId);
    el.textContent = text;
    el.className = 'message error';
}

function showSuccess(elementId, text) {
    const el = document.getElementById(elementId);
    el.textContent = text;
    el.className = 'message success';
}

function clearMessage(elementId) {
    const el = document.getElementById(elementId);
    el.textContent = '';
    el.className = 'message';
}

function showPage(name) {
    document.querySelectorAll('.page').forEach((page) => {
        page.classList.toggle('active', page.id === 'page-' + name);
    });
    document.querySelectorAll('.nav-btn[data-page]').forEach((button) => {
        button.classList.toggle('active', button.dataset.page === name);
    });
    if (name === 'home') loadHome();
    if (name === 'items') showItemsList();
    if (name === 'bookings') showBookings();
    if (name === 'search') {
        showSearchBrowse();
        loadSearchOptions();
    }
}

function showApp(username) {
    document.getElementById('hello-name').textContent = username;
    document.getElementById('auth-shell').classList.add('is-hidden');
    document.getElementById('app-screen').classList.add('is-visible');
    showPage('home');
}

const cityCacheKey = 'orca-city-coords';
let homeRequest = 0;
let homeMap = null;

function readCityCache() {
    try {
        const saved = JSON.parse(localStorage.getItem(cityCacheKey));
        return saved && typeof saved === 'object' ? saved : {};
    } catch (e) {
        return {};
    }
}

function wait(ms) {
    return new Promise((resolve) => setTimeout(resolve, ms));
}

async function lookupCity(name, cache) {
    if (Object.prototype.hasOwnProperty.call(cache, name)) return cache[name];
    const response = await fetch(
        'https://nominatim.openstreetmap.org/search?format=jsonv2&limit=1&q=' +
            encodeURIComponent(name),
        {headers: {Accept: 'application/json'}});
    if (!response.ok) throw new Error('geocode');
    const rows = await response.json();
    const row = Array.isArray(rows) ? rows[0] : null;
    const lat = row ? Number(row.lat) : NaN;
    const lon = row ? Number(row.lon) : NaN;
    const point = Number.isFinite(lat) && Number.isFinite(lon) ? {lat, lon} : null;
    cache[name] = point;
    localStorage.setItem(cityCacheKey, JSON.stringify(cache));
    return point;
}

function drawHomeMap() {
    const container = document.getElementById('world-map');
    if (homeMap) {
        homeMap.destroy();
        homeMap = null;
    }
    container.replaceChildren();
    homeMap = new jsVectorMap({
        selector: '#world-map',
        map: 'world',
        zoomOnScroll: true,
        zoomOnScrollSpeed: 0.5,
        zoomButtons: true,
        zoomStep: 2,
        zoomMin: 1,
        zoomMax: 8,
        regionsSelectable: false,
        markersSelectable: false,
        regionStyle: {
            initial: {fill: '#d7e6de', stroke: '#f7f4ee', strokeWidth: 0.7},
            hover: {fill: '#c5dbd1', fillOpacity: 1}
        },
        markerStyle: {
            initial: {fill: '#0c1916', stroke: '#fffdf8', strokeWidth: 2, r: 5},
            hover: {fill: '#1a3330', stroke: '#b7d4c8'}
        }
    });
}

async function markCities(names, requestId) {
    const cache = readCityCache();
    for (let i = 0; i < names.length; i++) {
        if (requestId !== homeRequest) return;
        const name = names[i];
        const cached = Object.prototype.hasOwnProperty.call(cache, name);
        let point = null;
        try {
            point = cached ? cache[name] : await lookupCity(name, cache);
        } catch (e) {
            point = null;
        }
        if (requestId === homeRequest && homeMap && point) {
            homeMap.addMarkers([{name, coords: [point.lat, point.lon]}]);
        }
        if (!cached && i < names.length - 1) await wait(1100);
    }
}

const seenPickupsKey = 'orca-seen-pickups';

function readSeenPickups() {
    try {
        const saved = JSON.parse(localStorage.getItem(seenPickupsKey));
        return Array.isArray(saved) ? saved : [];
    } catch (e) {
        return [];
    }
}

function rememberPickup(bookingId) {
    const seen = readSeenPickups();
    if (!seen.includes(bookingId)) seen.push(bookingId);
    localStorage.setItem(seenPickupsKey, JSON.stringify(seen));
}

function renderHomeNotices(mine, incoming) {
    const box = document.getElementById('home-notices');
    box.replaceChildren();
    const seen = readSeenPickups();
    const cards = [];

    mine.forEach((booking) => {
        if (booking.notice)
            cards.push({id: booking.bookingId, text: booking.notice, pickup: false});
        if (booking.canPickup && !seen.includes(booking.bookingId)) {
            cards.push({
                id: booking.bookingId,
                text: 'Time to pick up ' + booking.title + '. Dates: ' + booking.startDate +
                    ' to ' + booking.endDate + '.',
                pickup: true
            });
        }
    });
    incoming.forEach((booking) => {
        if (booking.notice)
            cards.push({id: booking.bookingId, text: booking.notice, pickup: false});
    });

    cards.forEach((card) => {
        const node = element('div', 'home-notice');
        node.appendChild(element('p', '', card.text));
        const button = element('button', 'home-notice-ok', 'Got it');
        button.type = 'button';
        button.addEventListener('click', () => dismissHomeNotice(node, card));
        node.appendChild(button);
        box.appendChild(node);
    });
}

async function dismissHomeNotice(node, card) {
    const button = node.querySelector('button');
    button.disabled = true;
    const error = node.querySelector('.home-notice-error');
    if (error) error.remove();
    if (card.pickup) {
        rememberPickup(card.id);
        node.remove();
        return;
    }
    try {
        await requestJson('/api/notices/read', {
            method: 'POST',
            headers: {'Content-Type': 'application/json'},
            body: JSON.stringify({bookingIds: [card.id]})
        });
        node.remove();
    } catch (e) {
        button.disabled = false;
        if (e.status === 401) return;
        node.appendChild(element('p', 'home-notice-error', e.message || 'Server connection error'));
    }
}

async function loadHomeNotices(requestId) {
    try {
        const mine = await requestJson('/api/my-bookings');
        if (requestId !== homeRequest) return;
        const incoming = await requestJson('/api/incoming-bookings');
        if (requestId !== homeRequest) return;
        renderHomeNotices(mine, incoming);
    } catch (e) {
        if (e.status === 401 || requestId !== homeRequest) return;
        showError('home-message', e.message || 'Server connection error');
    }
}

async function loadHome() {
    const requestId = ++homeRequest;
    clearMessage('home-message');
    document.getElementById('home-notices').replaceChildren();
    loadHomeNotices(requestId);
    try {
        const stats = await requestJson('/api/statistics');
        if (requestId !== homeRequest) return;
        document.getElementById('stat-users').textContent = stats.users;
        document.getElementById('stat-items').textContent = stats.items;
        document.getElementById('stat-bookings').textContent = stats.bookings;
    } catch (e) {
        if (e.status === 401 || requestId !== homeRequest) return;
        showError('home-message', e.message || 'Server connection error');
    }

    try {
        const cities = await requestJson('/api/cities');
        if (requestId !== homeRequest) return;
        drawHomeMap();
        markCities(cities, requestId);
    } catch (e) {
        if (e.status === 401 || requestId !== homeRequest) return;
        showError('home-message', e.message || 'Server connection error');
    }
}

function showAuth() {
    document.getElementById('app-screen').classList.remove('is-visible');
    document.getElementById('auth-shell').classList.remove('is-hidden');
    showLogin();
}

// ============ Input validation ============

function validateUsername(username) {
    if (!username || username.length < 3 || username.length > 20) {
        return 'Username must be from 3 to 20 characters.';
    }

    return null;
}

function validatePassword(password) {
    if (!password || password.length < 6) {
        return 'Password must be at least 6 characters.';
    }
    return null;
}

function validatePasswordsMatch(p1, p2) {
    if (p1 !== p2) {
        return 'Typo in the second password.';
    }
    return null;
}

// ============ Server requests ============

async function submitLogin(event) {
    event.preventDefault();

    const username = document.getElementById('login-username').value.trim();
    const password = document.getElementById('login-password').value;

    clearMessage('login-message');

    const err = validateUsername(username) || validatePassword(password);
    if (err) {
        showError('login-message', err);
        return;
    }

    const button = document.querySelector('#login-form button');
    button.disabled = true;

    try {
        const response = await fetch('/api/login', {
            method: 'POST',
            headers: {'Content-Type': 'application/json'},
            body: JSON.stringify({username, password})
        });

        const data = await response.json();

        if (data.ok) {
            showApp(username);
        } else {
            showError('login-message', data.message || 'Login failed');
        }
    } catch (e) {
        showError('login-message', 'Server connection error');
    } finally {
        button.disabled = false;
    }
}

async function submitRegister(event) {
    event.preventDefault();

    const username = document.getElementById('register-username').value.trim();
    const password = document.getElementById('register-password').value;
    const passwordDouble = document.getElementById('register-password-double').value;

    clearMessage('register-message');

    const err = validateUsername(username) || validatePassword(password) ||
        validatePasswordsMatch(password, passwordDouble);

    if (err) {
        showError('register-message', err);
        return;
    }

    const button = document.querySelector('#register-form button');
    button.disabled = true;

    try {
        const response = await fetch('/api/register', {
            method: 'POST',
            headers: {'Content-Type': 'application/json'},
            body: JSON.stringify({username, password, passwordDouble})
        });

        const data = await response.json();

        if (data.ok) {
            showSuccess('register-message', 'Account created! Switching to log in...');
            setTimeout(() => {
                showLogin();
                document.getElementById('login-username').value = username;
            }, 1000);
        } else {
            showError('register-message', data.message || 'Registration failed');
        }
    } catch (e) {
        showError('register-message', 'Server connection error');
    } finally {
        button.disabled = false;
    }
}

// ============ My items ============

let itemEditingId = null;
let itemDetailId = null;
let currentItem = null;
let categoriesLoaded = false;
let itemsRequest = 0;

function element(tag, className, text) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text != null) node.textContent = text;
    return node;
}

function showItemPanel(name) {
    document.getElementById('items-list-view').hidden = name !== 'list';
    document.getElementById('item-form').hidden = name !== 'form';
    document.getElementById('items-detail-view').hidden = name !== 'detail';
}

async function requestJson(url, options) {
    let response;
    try {
        response = await fetch(url, options);
    } catch (e) {
        throw new Error('Server connection error');
    }

    let data = null;
    try {
        data = await response.json();
    } catch (e) {
        throw new Error('Server connection error');
    }

    if (response.status === 401) {
        showAuth();
        const error = new Error(data.message || 'Not logged in');
        error.status = 401;
        throw error;
    }
    if (!response.ok) {
        const error = new Error((data && data.message) || 'Request failed');
        error.status = response.status;
        throw error;
    }
    return data;
}

function statusLabel(status) {
    return status === 'busy' ? 'Busy' : 'Free';
}

async function ensureCategories() {
    if (categoriesLoaded) return;
    const names = await requestJson('/api/categories');
    const select = document.getElementById('item-category');
    select.replaceChildren();
    names.forEach((name) => {
        const option = document.createElement('option');
        option.value = name;
        option.textContent = name;
        select.appendChild(option);
    });
    categoriesLoaded = true;
}

function renderItemList(items) {
    const list = document.getElementById('item-list');
    list.replaceChildren();
    if (!items.length) {
        list.appendChild(element('p', 'empty-note', 'You have not published anything yet.'));
        return;
    }

    items.forEach((item) => {
        const card = element('button', 'item-card');
        card.type = 'button';
        const text = element('span');
        text.appendChild(element('span', 'item-card-title', item.title));
        text.appendChild(element('span', 'item-card-city', item.city));
        card.appendChild(text);
        card.appendChild(element(
            'span', 'pill pill-' + (item.status === 'busy' ? 'busy' : 'free'),
            statusLabel(item.status)));
        card.addEventListener('click', () => openItem(item.id));
        list.appendChild(card);
    });
}

async function showItemsList(notice) {
    const requestId = ++itemsRequest;
    itemEditingId = null;
    showItemPanel('list');
    clearMessage('items-message');
    if (notice) showSuccess('items-message', notice);

    try {
        const items = await requestJson('/api/my-items');
        if (requestId !== itemsRequest) return;
        renderItemList(items);
    } catch (e) {
        if (e.status === 401 || requestId !== itemsRequest) return;
        showError('items-message', e.message || 'Server connection error');
    }
}

function openDeleteDialog() {
    document.getElementById('item-delete-name').textContent = currentItem ? currentItem.title : '';
    clearMessage('item-delete-message');
    document.getElementById('item-delete-dialog').hidden = false;
}

function closeDeleteDialog() {
    document.getElementById('item-delete-dialog').hidden = true;
}

async function openItemForm(item) {
    clearMessage('item-form-message');
    closeDeleteDialog();

    try {
        await ensureCategories();
    } catch (e) {
        if (e.status === 401) return;
        showItemPanel('form');
        showError('item-form-message', e.message || 'Server connection error');
        return;
    }

    document.getElementById('item-form').reset();
    if (item) {
        itemEditingId = item.id;
        document.getElementById('item-form-heading').textContent = 'Edit item';
        document.getElementById('item-title').value = item.title || '';
        document.getElementById('item-description').value = item.description || '';
        document.getElementById('item-category').value = item.category || '';
        document.getElementById('item-city').value = item.city || '';
        document.getElementById('item-price').value = item.pricePerDay || '';
    } else {
        itemEditingId = null;
        document.getElementById('item-form-heading').textContent = 'New item';
    }
    showItemPanel('form');
}

function closeItemForm() {
    const id = itemEditingId;
    if (id)
        openItem(id);
    else
        showItemsList();
}

function renderBookings(bookings) {
    const box = document.getElementById('item-detail-bookings');
    box.replaceChildren();
    if (!bookings.length) {
        box.appendChild(element('p', 'empty-note', 'No bookings yet.'));
        return;
    }

    bookings.forEach((booking) => {
        const row = element('div', 'booking-row-detailed');

        // Левая часть (Имя и Даты)
        const leftPart = element('div', 'booking-left');
        const datesBlock = element('span', 'booking-dates');
        datesBlock.appendChild(document.createTextNode(booking.startDate));
        datesBlock.appendChild(element('span', 'date-arrow', '→'));
        datesBlock.appendChild(document.createTextNode(booking.endDate));
        leftPart.appendChild(datesBlock);
        const rightPart = element('div', 'booking-right');
        rightPart.appendChild(
            element('span', 'pill pill-' + booking.status, bookingStatusLabel(booking.status)));

        row.appendChild(leftPart);
        row.appendChild(rightPart);

        box.appendChild(row);
    });
}

async function openItem(id) {
    itemDetailId = id;
    currentItem = null;
    closeDeleteDialog();
    clearMessage('item-detail-message');
    showItemPanel('detail');
    document.getElementById('item-detail-title').textContent = '';
    document.getElementById('item-detail-city').textContent = '';
    document.getElementById('item-detail-category').textContent = '';
    document.getElementById('item-detail-price').textContent = '';
    document.getElementById('item-detail-description').textContent = '';
    document.getElementById('item-detail-status').textContent = '';
    document.getElementById('item-detail-bookings').replaceChildren();

    try {
        const item = await requestJson('/api/items?id=' + encodeURIComponent(id));
        const bookings = await requestJson('/api/bookings?itemId=' + encodeURIComponent(id));
        if (itemDetailId !== id) return;
        currentItem = item;
        document.getElementById('item-detail-title').textContent = item.title;
        document.getElementById('item-detail-city').textContent = item.city;
        document.getElementById('item-detail-category').textContent = item.category;
        document.getElementById('item-detail-price').textContent = formatMoney(item.pricePerDay);
        document.getElementById('item-detail-description').textContent =
            item.description || 'No description.';
        const status = document.getElementById('item-detail-status');
        status.textContent = statusLabel(item.status);
        status.className = 'pill pill-' + (item.status === 'busy' ? 'busy' : 'free');
        renderBookings(bookings);
    } catch (e) {
        if (e.status === 401 || itemDetailId !== id) return;
        showError('item-detail-message', e.message || 'Server connection error');
    }
}

async function submitItem(event) {
    event.preventDefault();

    const title = document.getElementById('item-title').value.trim();
    const description = document.getElementById('item-description').value.trim();
    const category = document.getElementById('item-category').value;
    const city = document.getElementById('item-city').value.trim();
    clearMessage('item-form-message');

    if (!title) {
        showError('item-form-message', 'Title cannot be empty');
        return;
    }
    if (title.length > 100) {
        showError('item-form-message', 'Title is too long (max 100 characters)');
        return;
    }
    if (!category) {
        showError('item-form-message', 'Invalid category');
        return;
    }
    if (!city) {
        showError('item-form-message', 'City cannot be empty');
        return;
    }
    const pricePerDay = Number(document.getElementById('item-price').value);
    if (!Number.isFinite(pricePerDay) || pricePerDay <= 0) {
        showError('item-form-message', 'Price per day must be a positive number');
        return;
    }

    const button = document.querySelector('#item-form button[type="submit"]');
    button.disabled = true;
    const editingId = itemEditingId;
    const body = {title, description, category, city, pricePerDay};
    if (editingId) body.id = editingId;

    try {
        await requestJson('/api/items', {
            method: editingId ? 'PUT' : 'POST',
            headers: {'Content-Type': 'application/json'},
            body: JSON.stringify(body)
        });
        await showItemsList(editingId ? 'Item updated.' : 'Item published.');
    } catch (e) {
        if (e.status === 401) return;
        showError('item-form-message', e.message || 'Server connection error');
    } finally {
        button.disabled = false;
    }
}

async function deleteCurrentItem() {
    const button = document.getElementById('item-delete-yes');
    button.disabled = true;
    clearMessage('item-delete-message');
    try {
        await requestJson('/api/items?id=' + encodeURIComponent(itemDetailId), {method: 'DELETE'});
        closeDeleteDialog();
        await showItemsList('Item deleted.');
    } catch (e) {
        if (e.status === 401) return;
        showError('item-delete-message', e.message || 'Server connection error');
    } finally {
        button.disabled = false;
    }
}

// ============ Bookings ============

let bookingsRequest = 0;
let cancelBookingId = null;
let payBookingId = null;
let payPath = null;
let bookingActionBusy = false;

function formatMoney(amount) {
    const value = Number(amount);
    const text = Number.isFinite(value) ? value.toFixed(2) : '0.00';
    return text + ' BYN';
}

function bookingStatusLabel(status) {
    const labels = {
        reserved: 'Reserved',
        active: 'Active',
        overdue: 'Overdue',
        returned: 'Returned',
        cancelled: 'Cancelled'
    };
    return labels[status] || status;
}

function renderBookingCards(elementId, bookings, personLabel, emptyText) {
    const box = document.getElementById(elementId);
    box.replaceChildren();
    if (!bookings.length) {
        box.appendChild(element('p', 'empty-note', emptyText));
        return;
    }

    bookings.forEach((booking) => {
        const card = element('article', 'booking-card');

        // 1. СНАЧАЛА СОЗДАЕМ И ДОБАВЛЯЕМ ДАТЫ
        const dateRow = element('div', 'booking-dates-block');

        const startDateBlock = element('div', 'date-col');
        startDateBlock.appendChild(element('span', 'date-value', booking.startDate));

        const dateArrow = element('span', 'date-arrow', '→');

        const endDateBlock = element('div', 'date-col');
        endDateBlock.appendChild(element('span', 'date-value', booking.endDate));

        dateRow.appendChild(startDateBlock);
        dateRow.appendChild(dateArrow);
        dateRow.appendChild(endDateBlock);

        const info = element('div', 'booking-info');
        info.appendChild(element('h3', 'booking-card-title', booking.title));
        info.appendChild(element('p', 'booking-meta', 'City: ' + (booking.city || '')));
        info.appendChild(
            element('p', 'booking-meta', personLabel + ': ' + (booking.username || '')));
        info.appendChild(
            element('p', 'booking-meta', 'Price per day: ' + formatMoney(booking.pricePerDay)));

        const main = element('div', 'booking-main');
        main.appendChild(info);
        main.appendChild(dateRow);
        const status = booking.status || '';
        main.appendChild(element('span', 'pill pill-' + status, bookingStatusLabel(status)));
        card.appendChild(main);

        const actions = element('div', 'booking-actions');
        if (booking.canPickup) {
            actions.appendChild(bookingButton('Pick up', 'solid-btn', () => {
                runBookingAction(booking.bookingId, '/api/bookings/pickup', 'Marked as picked up.');
            }));
        }
        if (booking.canReturn) {
            actions.appendChild(bookingButton('Return', 'solid-btn', () => {
                openPayDialog(booking, 'return');
            }));
        }
        if (booking.canPay) {
            actions.appendChild(bookingButton('Pay', 'solid-btn', () => {
                openPayDialog(booking, 'pay');
            }));
        }
        if (booking.canCancel) {
            actions.appendChild(bookingButton('Cancel', 'danger-btn', () => {
                openCancelDialog(booking);
            }));
        }
        const footer = element('div', 'booking-footer');
        footer.appendChild(actions);
        const due = element('div', 'booking-due');
        due.appendChild(element('span', 'booking-due-label', booking.paid ? 'Paid' : 'To pay'));
        due.appendChild(element('span', 'booking-due-value', formatMoney(booking.amount)));
        footer.appendChild(due);
        card.appendChild(footer);
        box.appendChild(card);
    });
}

function bookingButton(label, className, onClick) {
    const button = element('button', className, label);
    button.type = 'button';
    button.addEventListener('click', onClick);
    return button;
}

async function showBookings(notice) {
    const requestId = ++bookingsRequest;
    closeCancelDialog();
    closePayDialog();
    clearMessage('bookings-message');
    if (notice) showSuccess('bookings-message', notice);

    try {
        const mine = await requestJson('/api/my-bookings');
        const incoming = await requestJson('/api/incoming-bookings');
        if (requestId !== bookingsRequest) return;
        renderBookingCards('my-bookings', mine, 'Owner', 'You have not borrowed anything yet.');
        renderBookingCards(
            'incoming-bookings', incoming, 'Borrower', 'Nobody has booked your things yet.');
    } catch (e) {
        if (e.status === 401 || requestId !== bookingsRequest) return;
        showError('bookings-message', e.message || 'Server connection error');
    }
}

function setBookingButtonsDisabled(disabled) {
    document.querySelectorAll('#page-bookings .booking-actions button').forEach((button) => {
        button.disabled = disabled;
    });
}

async function runBookingAction(bookingId, path, notice) {
    if (bookingActionBusy) return;
    bookingActionBusy = true;
    setBookingButtonsDisabled(true);
    clearMessage('bookings-message');
    try {
        await requestJson(path, {
            method: 'POST',
            headers: {'Content-Type': 'application/json'},
            body: JSON.stringify({bookingId})
        });
        await showBookings(notice);
    } catch (e) {
        if (e.status === 401) return;
        setBookingButtonsDisabled(false);
        showError('bookings-message', e.message || 'Server connection error');
    } finally {
        bookingActionBusy = false;
    }
}

function openCancelDialog(booking) {
    cancelBookingId = booking.bookingId;
    document.getElementById('booking-cancel-name').textContent = booking.title || '';
    clearMessage('booking-cancel-message');
    document.getElementById('booking-cancel-dialog').hidden = false;
}

function closeCancelDialog() {
    cancelBookingId = null;
    document.getElementById('booking-cancel-dialog').hidden = true;
}

function openPayDialog(booking, mode) {
    payBookingId = booking.bookingId;
    payPath = mode === 'return' ? '/api/bookings/return' : '/api/bookings/pay';
    document.getElementById('booking-pay-heading').textContent =
        mode === 'return' ? 'Return this item?' : 'Pay this bill?';
    document.getElementById('booking-pay-name').textContent = booking.title || '';
    document.getElementById('booking-pay-amount').textContent =
        'To pay: ' + formatMoney(booking.amount);
    clearMessage('booking-pay-message');
    document.getElementById('booking-pay-dialog').hidden = false;
}

function closePayDialog() {
    payBookingId = null;
    payPath = null;
    document.getElementById('booking-pay-dialog').hidden = true;
}

async function confirmPayBooking() {
    if (bookingActionBusy || !payBookingId || !payPath) return;
    bookingActionBusy = true;
    const bookingId = payBookingId;
    const path = payPath;
    const button = document.getElementById('booking-pay-yes');
    button.disabled = true;
    clearMessage('booking-pay-message');
    try {
        await requestJson(path, {
            method: 'POST',
            headers: {'Content-Type': 'application/json'},
            body: JSON.stringify({bookingId})
        });
        closePayDialog();
        await showBookings(path.endsWith('/return') ? 'Marked as returned.' : 'Payment recorded.');
    } catch (e) {
        if (e.status === 401) return;
        showError('booking-pay-message', e.message || 'Server connection error');
    } finally {
        bookingActionBusy = false;
        button.disabled = false;
    }
}

async function confirmCancelBooking() {
    if (bookingActionBusy) return;
    bookingActionBusy = true;
    const bookingId = cancelBookingId;
    const button = document.getElementById('booking-cancel-yes');
    button.disabled = true;
    clearMessage('booking-cancel-message');
    try {
        await requestJson('/api/bookings/cancel', {
            method: 'POST',
            headers: {'Content-Type': 'application/json'},
            body: JSON.stringify({bookingId})
        });
        closeCancelDialog();
        await showBookings('Booking cancelled.');
    } catch (e) {
        if (e.status === 401) return;
        showError('booking-cancel-message', e.message || 'Server connection error');
    } finally {
        bookingActionBusy = false;
        button.disabled = false;
    }
}

// ============ Search ============

let searchItemId = 0;
let searchItemRequest = 0;
let searchPicker = null;
let busyRanges = [];
let searchOptionsLoaded = false;
let selectedCategory = '';
let searchRequest = 0;
let searchQuery = null;
let searchPage = 1;
let searchPages = 0;

async function loadSearchOptions() {
    if (searchOptionsLoaded) return;
    try {
        const cities = await requestJson('/api/cities');
        const select = document.getElementById('search-city');
        cities.forEach((city) => {
            const option = document.createElement('option');
            option.value = city;
            option.textContent = city;
            select.appendChild(option);
        });

        const categories = await requestJson('/api/categories');
        const grid = document.getElementById('category-grid');
        grid.replaceChildren();
        categories.forEach((name) => {
            const tile = element('button', 'category-tile', name);
            tile.type = 'button';
            tile.dataset.category = name;
            tile.addEventListener('click', () => selectCategory(name));
            grid.appendChild(tile);
        });

        searchOptionsLoaded = true;
    } catch (e) {
        if (e.status === 401) return;
        showError('search-message', e.message || 'Server connection error');
    }
}

function updateSearchButton() {
    const input = document.getElementById('search-input');
    document.getElementById('search-button').disabled = input.value.trim().length === 0;
}

function markSelectedCategory() {
    document.querySelectorAll('.category-tile').forEach((tile) => {
        tile.classList.toggle('is-selected', tile.dataset.category === selectedCategory);
    });
}

function selectCategory(name) {
    if (selectedCategory === name) {
        // Повторное нажатие снимает выбор и возвращает первую страницу поиска.
        showSearchBrowse();
        return;
    }
    selectedCategory = name;
    markSelectedCategory();
    runSearch({
        city: document.getElementById('search-city').value,
        category: selectedCategory,
        title: ''
    });
}

function submitSearch(event) {
    event.preventDefault();

    const input = document.getElementById('search-input');
    // Enter на странице результатов с нетронутой строкой просто повторяет поиск.
    if (input.classList.contains('is-result') && searchQuery) {
        runSearch(searchQuery, 1);
        return;
    }

    const title = input.value.trim();
    if (!title) return;

    // Поиск по названию сбрасывает выбранную категорию (сервер не принимает оба фильтра).
    selectedCategory = '';
    markSelectedCategory();
    runSearch({city: document.getElementById('search-city').value, category: '', title});
}

// Показываем на второй странице поиска то, что ввёл пользователь: название или категорию.
// Текст остаётся в строке, но светлее; его можно стереть и искать заново.
function showSearchFieldText(query) {
    const input = document.getElementById('search-input');
    input.value = query.category || query.title || '';
    input.classList.add('is-result');
    updateSearchButton();
}

// Возвращаем страницу поиска в исходное состояние (первая страница с категориями).
function showSearchBrowse() {
    searchRequest++;
    searchQuery = null;
    searchPage = 1;
    searchPages = 0;
    selectedCategory = '';
    markSelectedCategory();
    document.getElementById('search-city').value = '';
    resetSearchFieldText();
    document.getElementById('search-back').hidden = true;
    document.getElementById('search-home').hidden = false;
    document.getElementById('search-item-view').hidden = true;
    document.getElementById('search-results-view').hidden = true;
    document.getElementById('search-browse').hidden = false;
    document.getElementById('search-results').replaceChildren();
    document.getElementById('search-pagination').replaceChildren();
    clearMessage('search-message');
}

// Возвращаем строку поиска в исходное состояние первой страницы.
function resetSearchFieldText() {
    const input = document.getElementById('search-input');
    input.value = '';
    input.classList.remove('is-result');
    updateSearchButton();
}

function renderSearchResults(data) {
    const box = document.getElementById('search-results');
    box.replaceChildren();
    if (!data.items.length) {
        box.appendChild(element('p', 'empty-note', 'Nothing found for this search.'));
        return;
    }

    data.items.forEach((item) => {
        const card = element('button', 'item-card');
        card.type = 'button';
        const text = element('span');
        text.appendChild(element('span', 'item-card-title', item.title));
        text.appendChild(element('span', 'item-card-city', item.city));
        card.appendChild(text);
        card.appendChild(element(
            'span', 'pill pill-' + (item.status === 'busy' ? 'busy' : 'free'),
            statusLabel(item.status)));
        card.addEventListener('click', () => openSearchItem(item.id));
        box.appendChild(card);
    });
}

function renderPagination() {
    const box = document.getElementById('search-pagination');
    box.replaceChildren();
    if (searchPages <= 1) return;

    if (searchPage > 1) {
        const previous = element('button', 'back-btn', 'Previous page');
        previous.type = 'button';
        previous.addEventListener('click', () => runSearch(searchQuery, searchPage - 1));
        box.appendChild(previous);
    }

    if (searchPage < searchPages) {
        const next = element('button', 'next-page-btn', 'Next page');
        next.type = 'button';
        next.addEventListener('click', () => runSearch(searchQuery, searchPage + 1));
        box.appendChild(next);
    }
}

function isoDate(date) {
    const month = String(date.getMonth() + 1).padStart(2, '0');
    const day = String(date.getDate()).padStart(2, '0');
    return date.getFullYear() + '-' + month + '-' + day;
}

function rangeHitsBusy(start, end) {
    return busyRanges.some((range) => start <= range.end && range.start <= end);
}

function ensureSearchPicker() {
    if (searchPicker) return;
    searchPicker = flatpickr('#search-item-dates', {
        inline: true,
        mode: 'range',
        dateFormat: 'Y-m-d',
        minDate: 'today',
        disable: [(date) => busyRanges.some((range) => {
            const day = isoDate(date);
            return range.start <= day && day <= range.end;
        })],
        onDayCreate(selectedDates, dateStr, instance, dayElem) {
            const day = isoDate(dayElem.dateObj);
            if (busyRanges.some((range) => range.start <= day && day <= range.end)) {
                dayElem.classList.add('is-busy');
            }
        },
        onChange(dates) {
            const button = document.getElementById('search-book');
            button.disabled = dates.length < 2;
            if (dates.length < 2) return;
            const start = isoDate(dates[0]);
            const end = isoDate(dates[1]);
            if (rangeHitsBusy(start, end)) {
                searchPicker.clear();
                showError('search-item-message', 'These dates are busy');
                return;
            }
            clearMessage('search-item-message');
        }
    });
}

async function openSearchItem(id) {
    const requestId = ++searchItemRequest;
    searchItemId = id;
    document.getElementById('search-home').hidden = true;
    document.getElementById('search-item-view').hidden = false;
    clearMessage('search-item-message');
    document.getElementById('search-book').disabled = true;

    try {
        const item = await requestJson('/api/items?id=' + encodeURIComponent(id));
        const bookings = await requestJson('/api/bookings?itemId=' + encodeURIComponent(id));
        if (requestId !== searchItemRequest) return;

        document.getElementById('search-item-title').textContent = item.title;
        document.getElementById('search-item-city').textContent = item.city;
        document.getElementById('search-item-category').textContent = item.category;
        document.getElementById('search-item-price').textContent = formatMoney(item.pricePerDay);
        document.getElementById('search-item-description').textContent = item.description || '';
        const status = document.getElementById('search-item-status');
        status.textContent = statusLabel(item.status);
        status.className = 'pill pill-' + (item.status === 'busy' ? 'busy' : 'free');

        busyRanges = bookings
                         .filter(
                             (booking) => booking.status === 'reserved' ||
                                 booking.status === 'active' || booking.status === 'overdue')
                         .map((booking) => ({start: booking.startDate, end: booking.endDate}));
        ensureSearchPicker();
        searchPicker.set('minDate', 'today');
        searchPicker.clear();
        searchPicker.redraw();
    } catch (e) {
        if (e.status === 401 || requestId !== searchItemRequest) return;
        showError('search-item-message', e.message || 'Server connection error');
    }
}

function closeSearchItem() {
    searchItemRequest++;
    document.getElementById('search-item-view').hidden = true;
    document.getElementById('search-home').hidden = false;
    if (searchPicker) searchPicker.clear();
}

function clearSearchDates() {
    if (searchPicker) searchPicker.clear();
    document.getElementById('search-book').disabled = true;
    clearMessage('search-item-message');
}

async function bookSearchItem() {
    if (!searchPicker || searchPicker.selectedDates.length < 2 || !searchItemId) {
        showError('search-item-message', 'Choose the start and the end.');
        return;
    }
    const startDate = isoDate(searchPicker.selectedDates[0]);
    const endDate = isoDate(searchPicker.selectedDates[1]);
    if (rangeHitsBusy(startDate, endDate)) {
        searchPicker.clear();
        showError('search-item-message', 'These dates are busy');
        return;
    }

    const button = document.getElementById('search-book');
    button.disabled = true;
    try {
        await requestJson('/api/bookings', {
            method: 'POST',
            headers: {'Content-Type': 'application/json'},
            body: JSON.stringify({itemId: searchItemId, startDate, endDate})
        });
        await openSearchItem(searchItemId);
        const message = document.getElementById('search-item-message');
        if (!message.classList.contains('error')) showSuccess('search-item-message', 'Booked.');
    } catch (e) {
        if (e.status === 401) return;
        showError('search-item-message', e.message || 'Server connection error');
        button.disabled = !searchPicker || searchPicker.selectedDates.length < 2;
    }
}

async function runSearch(query, page) {
    searchQuery = query;
    searchPage = page || 1;
    document.getElementById('search-home').hidden = false;
    document.getElementById('search-item-view').hidden = true;
    clearMessage('search-message');

    const params = new URLSearchParams();
    if (query.city) params.set('city', query.city);
    if (query.category) params.set('category', query.category);
    if (query.title) params.set('q', query.title);
    if (searchPage > 1) params.set('page', String(searchPage));

    const requestId = ++searchRequest;
    const button = document.getElementById('search-button');
    button.disabled = true;
    try {
        const data = await requestJson('/api/search?' + params.toString());
        if (requestId !== searchRequest) return;
        searchPage = data.page;
        searchPages = data.pages;
        showSearchFieldText(query);
        document.getElementById('search-back').hidden = false;
        document.getElementById('search-browse').hidden = true;
        document.getElementById('search-results-view').hidden = false;
        renderSearchResults(data);
        renderPagination();
    } catch (e) {
        if (e.status === 401 || requestId !== searchRequest) return;
        showError('search-message', e.message || 'Server connection error');
    } finally {
        if (requestId === searchRequest) updateSearchButton();
    }
}

// ============ Event listeners ============

document.getElementById('login-form').addEventListener('submit', submitLogin);
document.getElementById('register-form').addEventListener('submit', submitRegister);
document.getElementById('new-item-button').addEventListener('click', () => openItemForm(null));
document.getElementById('item-form').addEventListener('submit', submitItem);
document.getElementById('item-form-back').addEventListener('click', closeItemForm);
document.getElementById('item-form-cancel').addEventListener('click', closeItemForm);
document.getElementById('item-back').addEventListener('click', () => showItemsList());
document.getElementById('item-edit').addEventListener('click', () => {
    if (currentItem) openItemForm(currentItem);
});
document.getElementById('item-delete').addEventListener('click', openDeleteDialog);
document.getElementById('item-delete-no').addEventListener('click', closeDeleteDialog);
document.getElementById('item-delete-yes').addEventListener('click', deleteCurrentItem);
document.getElementById('item-delete-dialog').addEventListener('click', (event) => {
    if (event.target.id === 'item-delete-dialog') closeDeleteDialog();
});
document.getElementById('booking-pay-no').addEventListener('click', closePayDialog);
document.getElementById('booking-pay-yes').addEventListener('click', confirmPayBooking);
document.getElementById('booking-pay-dialog').addEventListener('click', (event) => {
    if (event.target.id === 'booking-pay-dialog') closePayDialog();
});
document.getElementById('booking-cancel-no').addEventListener('click', closeCancelDialog);
document.getElementById('booking-cancel-yes').addEventListener('click', confirmCancelBooking);
document.getElementById('booking-cancel-dialog').addEventListener('click', (event) => {
    if (event.target.id === 'booking-cancel-dialog') closeCancelDialog();
});
document.getElementById('search-back').addEventListener('click', () => showSearchBrowse());
document.getElementById('search-item-back').addEventListener('click', closeSearchItem);
document.getElementById('search-dates-cancel').addEventListener('click', clearSearchDates);
document.getElementById('search-book').addEventListener('click', bookSearchItem);
document.getElementById('search-form').addEventListener('submit', submitSearch);
document.getElementById('search-input').addEventListener('input', (event) => {
    // Как только пользователь правит строку, показной текст снова становится обычным.
    event.target.classList.remove('is-result');
    updateSearchButton();
});
document.getElementById('search-city').addEventListener('change', () => {
    if (!searchQuery) return;
    // Город меняем прямо в текущем запросе: Default — все города, иначе выбранный.
    runSearch({...searchQuery, city: document.getElementById('search-city').value}, 1);
});
document.addEventListener('keydown', (event) => {
    if (event.key !== 'Escape') return;
    closeDeleteDialog();
    closeCancelDialog();
    closePayDialog();
});

// ============ Tabs for Bookings (Toggle Switch) ============

document.querySelectorAll('.toggle-btn').forEach((button) => {
    button.addEventListener('click', (event) => {
        const tabName = event.target.dataset.tab;
        if (!tabName) return;

        // 1. Переключаем активный класс у кнопок
        document.querySelectorAll('.toggle-btn').forEach((btn) => {
            btn.classList.toggle('active', btn.dataset.tab === tabName);
        });

        // 2. Прячем все контенты и показываем нужный
        document.querySelectorAll('.booking-tab-content').forEach((content) => {
            content.classList.remove('active-tab-content');
        });
        const activeContent = document.getElementById('tab-content-' + tabName);
        if (activeContent) {
            activeContent.classList.add('active-tab-content');
        }
    });
});

document.getElementById('app-screen').addEventListener('click', (event) => {
    const target = event.target.closest('[data-page]');
    if (!target) return;
    showPage(target.dataset.page);
});

document.getElementById('logout-button').addEventListener('click', async () => {
    try {
        await fetch('/api/logout', {method: 'POST'});
    } catch (e) {
        // The screen still returns to log in if the server is unreachable.
    }
    document.getElementById('login-password').value = '';
    showAuth();
});