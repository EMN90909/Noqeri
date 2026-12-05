use naga::valid::{Capabilities, ValidationFlags, Validator};
use std::{env, fs, io::Write};
fn main() {
    let args: Vec<String> = env::args().collect();
    if args.len() != 4 { eprintln!("usage: noqeri-wgsl-spirv <vertex|fragment|compute> <input.wgsl> <output.spv>"); std::process::exit(2); }
    let stage = match args[1].as_str() {
        "vertex" => naga::ShaderStage::Vertex,
        "fragment" => naga::ShaderStage::Fragment,
        "compute" => naga::ShaderStage::Compute,
        _ => panic!("unsupported shader stage"),
    };
    let source = fs::read_to_string(&args[2]).expect("read WGSL");
    let module = naga::front::wgsl::parse_str(&source).expect("parse WGSL");
    let info = Validator::new(ValidationFlags::all(), Capabilities::empty()).validate(&module).expect("validate WGSL");
    let options = naga::back::spv::Options::default();
    let pipeline = naga::back::spv::PipelineOptions { shader_stage: stage, entry_point: "main".into() };
    let words = naga::back::spv::write_vec(&module, &info, &options, Some(&pipeline)).expect("generate SPIR-V");
    let mut file = fs::File::create(&args[3]).expect("create SPIR-V");
    for word in words { file.write_all(&word.to_le_bytes()).expect("write SPIR-V"); }
}
