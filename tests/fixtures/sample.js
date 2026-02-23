const fs = require('fs');
const path = require('path');

class UserManager {
    constructor() {
        this.users = new Map();
        this.nextId = 1;
    }

    createUser(name, email) {
        const id = this.nextId++;
        const user = { id, name, email, createdAt: new Date() };
        this.users.set(id, user);
        return user;
    }

    fetchUser(id) {
        return this.users.get(id) || null;
    }

    deleteUser(id) {
        return this.users.delete(id);
    }

    updateUser(id, updates) {
        const user = this.fetchUser(id);
        if (!user) return null;
        Object.assign(user, updates);
        return user;
    }

    validateUser(user) {
        if (!user) return false;
        return typeof user.name === 'string' && user.name.length > 0;
    }

    listUsers() {
        return Array.from(this.users.values());
    }
}

function loadConfig(filepath) {
    if (!fs.existsSync(filepath)) {
        return {};
    }
    const content = fs.readFileSync(filepath, 'utf-8');
    return JSON.parse(content);
}

async function processRequest(req) {
    const manager = new UserManager();
    const user = manager.createUser(req.name, req.email);
    if (manager.validateUser(user)) {
        return { status: 'ok', user };
    }
    return { status: 'error' };
}

module.exports = { UserManager, loadConfig, processRequest };
