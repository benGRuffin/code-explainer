def factorial(n):
    """Multiply every whole number from n down to 1."""
    if n <= 1:
        return 1
    return n * factorial(n - 1)

for number in range(1, 6):
    print(number, factorial(number))
