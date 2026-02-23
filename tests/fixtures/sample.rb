require 'json'

class User
  attr_accessor :name, :email, :age

  def initialize(name, email, age = 0)
    @name = name
    @email = email
    @age = age
  end

  def validate
    !name.nil? && !name.empty? && !email.nil? && !email.empty?
  end

  def to_hash
    { name: @name, email: @email, age: @age }
  end
end

class UserRepository
  def initialize
    @users = {}
    @next_id = 1
  end

  def create_user(name, email)
    user = User.new(name, email)
    @users[@next_id] = user
    @next_id += 1
    user
  end

  def fetch_user(id)
    @users[id]
  end

  def delete_user(id)
    @users.delete(id)
  end

  def update_user(id, attrs)
    user = fetch_user(id)
    return nil unless user
    attrs.each { |k, v| user.send("#{k}=", v) }
    user
  end

  def list_users
    @users.values
  end
end

module DataProcessor
  def self.process(filepath)
    return nil unless File.exist?(filepath)
    data = JSON.parse(File.read(filepath))
    data
  end
end

if __FILE__ == $PROGRAM_NAME
  repo = UserRepository.new
  user = repo.create_user("Alice", "alice@example.com")
  puts "Created: #{user.to_hash}" if user.validate
end
