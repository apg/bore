package main

import (
	"fmt"
	"strings"
)

// User represents a user in the system.
type User struct {
	ID    int
	Name  string
	Email string
}

// UserRepository stores users.
type UserRepository struct {
	users map[int]*User
	nextID int
}

// NewUserRepository creates a new repository.
func NewUserRepository() *UserRepository {
	return &UserRepository{
		users:  make(map[int]*User),
		nextID: 1,
	}
}

// CreateUser adds a new user to the repository.
func (r *UserRepository) CreateUser(name, email string) *User {
	u := &User{
		ID:    r.nextID,
		Name:  name,
		Email: email,
	}
	r.users[r.nextID] = u
	r.nextID++
	return u
}

// FetchUser retrieves a user by ID.
func (r *UserRepository) FetchUser(id int) (*User, error) {
	u, ok := r.users[id]
	if !ok {
		return nil, fmt.Errorf("user %d not found", id)
	}
	return u, nil
}

// DeleteUser removes a user.
func (r *UserRepository) DeleteUser(id int) error {
	if _, ok := r.users[id]; !ok {
		return fmt.Errorf("user %d not found", id)
	}
	delete(r.users, id)
	return nil
}

// ValidateUser checks user fields.
func ValidateUser(u *User) bool {
	if u == nil {
		return false
	}
	return len(strings.TrimSpace(u.Name)) > 0 && len(u.Email) > 0
}

func main() {
	repo := NewUserRepository()
	user := repo.CreateUser("Alice", "alice@example.com")
	fmt.Printf("Created: %+v\n", user)

	fetched, err := repo.FetchUser(user.ID)
	if err == nil {
		fmt.Printf("Fetched: %+v\n", fetched)
	}

	if ValidateUser(fetched) {
		fmt.Println("User is valid")
	}
}
