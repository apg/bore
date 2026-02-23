import java.util.HashMap;
import java.util.Map;
import java.util.List;
import java.util.ArrayList;

public class UserService {
    private Map<Integer, User> users;
    private int nextId;

    public UserService() {
        this.users = new HashMap<>();
        this.nextId = 1;
    }

    public User createUser(String name, String email) {
        User user = new User(nextId, name, email);
        users.put(nextId, user);
        nextId++;
        return user;
    }

    public User fetchUser(int id) {
        return users.get(id);
    }

    public boolean deleteUser(int id) {
        return users.remove(id) != null;
    }

    public boolean validateUser(User user) {
        if (user == null) return false;
        return user.getName() != null && !user.getName().isEmpty();
    }

    public List<User> listUsers() {
        return new ArrayList<>(users.values());
    }
}

class User {
    private int id;
    private String name;
    private String email;

    public User(int id, String name, String email) {
        this.id = id;
        this.name = name;
        this.email = email;
    }

    public int getId() { return id; }
    public String getName() { return name; }
    public String getEmail() { return email; }

    public void setName(String name) { this.name = name; }
    public void setEmail(String email) { this.email = email; }
}
