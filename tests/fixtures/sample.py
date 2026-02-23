import os
import json
from collections import defaultdict

class UserService:
    """Service for managing users."""

    def __init__(self):
        self.users = {}
        self.cache = defaultdict(list)

    def create_user(self, name, email):
        """Create a new user."""
        user_id = len(self.users) + 1
        self.users[user_id] = {"name": name, "email": email}
        return user_id

    def fetch_user(self, user_id):
        """Fetch a user by ID."""
        return self.users.get(user_id)

    def delete_user(self, user_id):
        """Remove a user."""
        if user_id in self.users:
            del self.users[user_id]
            return True
        return False

    def update_user(self, user_id, **kwargs):
        """Update user fields."""
        user = self.fetch_user(user_id)
        if user:
            user.update(kwargs)
            return True
        return False

    def validate_user(self, user_id):
        """Check if user data is valid."""
        user = self.fetch_user(user_id)
        if not user:
            return False
        return bool(user.get("name")) and bool(user.get("email"))

    def list_users(self):
        """Retrieve all users."""
        return list(self.users.values())


class AuthManager:
    """Handle authentication."""

    def __init__(self, user_service):
        self.user_service = user_service
        self.sessions = {}

    def login(self, user_id, password):
        """Authenticate a user."""
        user = self.user_service.fetch_user(user_id)
        if user and self.verify_password(password):
            self.sessions[user_id] = True
            return True
        return False

    def verify_password(self, password):
        """Check password validity."""
        return len(password) >= 8

    def logout(self, user_id):
        """End user session."""
        self.sessions.pop(user_id, None)


def process_data(filepath):
    """Load and process data from a file."""
    if not os.path.exists(filepath):
        return None
    with open(filepath) as f:
        data = json.load(f)
    return data


if __name__ == "__main__":
    svc = UserService()
    uid = svc.create_user("Alice", "alice@example.com")
    user = svc.fetch_user(uid)
    print(f"Created user: {user}")
