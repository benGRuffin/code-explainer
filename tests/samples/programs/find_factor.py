for number in range(2, 14):
    for divisor in range(2, number):
        if number % divisor == 0:
            print(number, "=", divisor, "x", number // divisor)
            break
    else:
        print(number, "is prime")
