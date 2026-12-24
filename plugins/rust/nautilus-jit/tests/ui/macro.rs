use nautilus_jit::function;

#[function]
fn choose(x: i64) -> i64 {
    match x {
        0 => 1,
        _ => 'a: loop {
            break 'a;
        },
    }
}

#[function]
fn count(n: i64) -> i64 {
    let mut last;
    for i in 0..=n {
        last = i;
    }
    let Some(x) = Some(1) else { return 0 };
    last
}

#[function]
async fn later() {}

fn main() {}
