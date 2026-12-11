use std::env;
use std::fs;
use std::process;

fn is_identifier_start(byte: u8) -> bool {
    byte.is_ascii_alphabetic() || byte == b'_'
}

fn is_identifier_byte(byte: u8) -> bool {
    byte.is_ascii_alphanumeric() || byte == b'_' || byte == b'.'
}

fn count_tokens(source: &[u8]) -> Result<usize, String> {
    let mut index = 0;
    let mut count = 0;
    while index < source.len() {
        let byte = source[index];
        if byte == b' ' || byte == b'\t' || byte == b'\r' || byte == b'\n' {
            index += 1;
            continue;
        }
        count += 1;
        if is_identifier_start(byte) {
            index += 1;
            while index < source.len() && is_identifier_byte(source[index]) {
                index += 1;
            }
            continue;
        }
        if byte.is_ascii_digit() || (byte == b'-' && index + 1 < source.len() && source[index + 1].is_ascii_digit()) {
            index += 1;
            while index < source.len() && source[index].is_ascii_digit() {
                index += 1;
            }
            if index < source.len() && source[index] == b'.' {
                index += 1;
                while index < source.len() && source[index].is_ascii_digit() {
                    index += 1;
                }
            }
            continue;
        }
        if byte == b'"' {
            index += 1;
            let mut closed = false;
            while index < source.len() && source[index] != b'\n' {
                if source[index] == b'\\' && index + 1 < source.len() {
                    index += 2;
                } else if source[index] == b'"' {
                    index += 1;
                    closed = true;
                    break;
                } else {
                    index += 1;
                }
            }
            if !closed {
                return Err("unterminated string literal".to_string());
            }
            continue;
        }
        index += 1;
        if index < source.len()
            && ((byte == b'!' || byte == b'<' || byte == b'>') && source[index] == b'=')
        {
            index += 1;
        }
    }
    Ok(count)
}

fn main() {
    let path = match env::args().nth(1) {
        Some(path) => path,
        None => {
            eprintln!("usage: rust_lexer_baseline FILE");
            process::exit(2);
        }
    };
    let source = match fs::read(path) {
        Ok(source) => source,
        Err(error) => {
            eprintln!("cannot read input: {error}");
            process::exit(2);
        }
    };
    match count_tokens(&source) {
        Ok(tokens) => println!("{{\"parser\":\"rust-std\",\"ok\":true,\"tokens\":{tokens}}}"),
        Err(error) => {
            println!("{{\"parser\":\"rust-std\",\"ok\":false,\"error\":\"{error}\"}}");
            process::exit(1);
        }
    }
}
