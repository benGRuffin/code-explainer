class Account:
    """A simple bank account."""

    fee = 2

    def __init__(self, owner, balance=0):
        self.owner = owner
        self.balance = balance

    def withdraw(self, amount):
        if amount + self.fee > self.balance:
            print("Not enough money")
            return False
        self.balance -= amount + self.fee
        return True


account = Account("Sam", 50)
for amount in [20, 100, 10]:
    worked = account.withdraw(amount)
    print(amount, worked, account.balance)
