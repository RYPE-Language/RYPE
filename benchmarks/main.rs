fn main() {
    let mut count = std::env::args().nth(1).unwrap().parse::<i64>().unwrap();
    let mut value: i64 = 1;
    while count > 0 {
        value = (value * 17 + count) % 1_000_003;
        count -= 1;
    }
    println!("{value}");
}
