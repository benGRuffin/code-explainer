def is_prime(number):
    if number < 2:
        return False
    divisor = 2
    while divisor * divisor <= number:
        if number % divisor == 0:
            return False
        divisor = divisor + 1
    return True

found = []
for candidate in range(1, 100):
    if not is_prime(candidate):
        continue
    found.append(candidate)
    if len(found) == 10:
        break
print(found)
