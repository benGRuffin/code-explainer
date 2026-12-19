age = 0
while True:
    try:
        age = int(input("Age: "))
        break
    except ValueError:
        print("Please type a number")
print(age)
