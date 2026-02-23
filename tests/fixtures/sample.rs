use std::collections::HashMap;

pub struct User {
    pub id: u64,
    pub name: String,
    pub email: String,
}

pub struct UserStore {
    users: HashMap<u64, User>,
    next_id: u64,
}

impl UserStore {
    pub fn new() -> Self {
        UserStore {
            users: HashMap::new(),
            next_id: 1,
        }
    }

    pub fn create_user(&mut self, name: &str, email: &str) -> u64 {
        let id = self.next_id;
        self.next_id += 1;
        let user = User {
            id,
            name: name.to_string(),
            email: email.to_string(),
        };
        self.users.insert(id, user);
        id
    }

    pub fn fetch_user(&self, id: u64) -> Option<&User> {
        self.users.get(&id)
    }

    pub fn delete_user(&mut self, id: u64) -> bool {
        self.users.remove(&id).is_some()
    }

    pub fn validate_user(&self, id: u64) -> bool {
        match self.fetch_user(id) {
            Some(user) => !user.name.is_empty() && !user.email.is_empty(),
            None => false,
        }
    }
}

fn process_users(store: &UserStore, ids: &[u64]) -> Vec<&User> {
    ids.iter()
        .filter_map(|id| store.fetch_user(*id))
        .filter(|u| !u.name.is_empty())
        .collect()
}

fn main() {
    let mut store = UserStore::new();
    let id = store.create_user("Alice", "alice@example.com");
    if store.validate_user(id) {
        println!("User {} is valid", id);
    }
}
