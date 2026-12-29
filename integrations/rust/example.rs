mod rype;

use rype::{Arg, Library, Value};

fn main() -> std::io::Result<()> {
    let path = std::env::args_os()
        .nth(1)
        .expect("Pass the path to Example.dll");
    // SAFETY: use the DLL built locally from integrations/example.
    let library = unsafe { Library::open(path)? };
    assert_eq!(
        library.call("Add", &[Arg::Int(20), Arg::Int(22)])?,
        Value::Int(42)
    );
    assert_eq!(
        library.call("Greeting", &[Arg::Text("RYPE")])?,
        Value::Text("Hello, RYPE!".into())
    );
    assert_eq!(
        library.call("Divide", &[Arg::Int(1), Arg::Int(0)])?,
        Value::Nil
    );
    assert_eq!(library.call("Add", &[Arg::Nil, Arg::Int(2)])?, Value::Nil);
    assert_eq!(
        library.call("Greeting", &[Arg::Text("🍌")])?,
        Value::Text("Hello, 🍌!".into())
    );
    assert_eq!(
        library.call("Add", &[Arg::Int(i64::MAX), Arg::Int(0)])?,
        Value::Int(i64::MAX)
    );
    assert!(library.call("Greeting", &[Arg::Text("a\0b")]).is_err());
    assert!(library.call("Missing", &[]).is_err());
    assert_eq!(
        library.call("Divide", &[Arg::Int(-7), Arg::Int(3)])?,
        Value::Int(-2)
    );
    println!("Rust checks passed");
    Ok(())
}
