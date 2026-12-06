fn abs(value Int) -> Int
    if value < 0
        return -value
    return value

fn min(left Int, right Int) -> Int
    if left < right
        return left
    return right

fn max(left Int, right Int) -> Int
    if left > right
        return left
    return right

fn clamp(value Int, lower Int, upper Int) -> Int
    if value < lower
        return lower
    if value > upper
        return upper
    return value

fn pow(base Int, exponent Int) -> Int
    var result Int = 1
    var index Int = 0
    while index < exponent
        result = result * base
        index = index + 1
    return result

fn factorial(value Int) -> Int
    var result Int = 1
    var index Int = 2
    while index <= value
        result = result * index
        index = index + 1
    return result

fn gcd(left Int, right Int) -> Int
    var a Int = abs(left)
    var b Int = abs(right)
    while b != 0
        let remainder Int = a % b
        a = b
        b = remainder
    return a

fn sum(values Array<Int>) -> Int
    var total Int = 0
    for value in values
        total = total + value
    return total

fn absFloat(value Float) -> Float
    if value < 0.0
        return -value
    return value

fn minFloat(left Float, right Float) -> Float
    if left < right
        return left
    return right

fn maxFloat(left Float, right Float) -> Float
    if left > right
        return left
    return right

fn clampFloat(value Float, lower Float, upper Float) -> Float
    if value < lower
        return lower
    if value > upper
        return upper
    return value

fn sqrt(value Float) -> Float
    if value <= 0.0
        return 0.0
    var estimate Float = value
    var iteration Int = 0
    while iteration < 32
        estimate = (estimate + value / estimate) / 2.0
        iteration = iteration + 1
    return estimate

fn powFloat(base Float, exponent Int) -> Float
    if exponent < 0
        return 1.0 / powFloat(base, -exponent)
    var result Float = 1.0
    var index Int = 0
    while index < exponent
        result = result * base
        index = index + 1
    return result

fn sumFloat(values Array<Float>) -> Float
    var total Float = 0.0
    for value in values
        total = total + value
    return total

fn mean(values Array<Float>) -> Float
    var total Float = 0.0
    var count Float = 0.0
    for value in values
        total = total + value
        count = count + 1.0
    if count == 0.0
        return 0.0
    return total / count
