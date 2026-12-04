// SPDX-License-Identifier: Apache-2.0
use std::{env, error::Error};
fn main() -> Result<(), Box<dyn Error>> {
    let path=env::args().nth(1).ok_or("input required")?;
    let mut reader=csv::ReaderBuilder::new().has_headers(true).from_path(path)?;
    let mut record=csv::ByteRecord::new();
    let mut rows=0u64;let mut bytes=0u64;
    while reader.read_byte_record(&mut record)? {
        rows+=1; for field in record.iter(){bytes+=field.len() as u64;}
    }
    println!("{rows} {bytes}");Ok(())
}
