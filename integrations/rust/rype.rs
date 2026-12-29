//! Windows x64 bindings to a RYPE DLL. Standard library only.

use std::ffi::{c_char, c_void, CStr, CString};
use std::io::{self, Error, ErrorKind};
use std::os::windows::ffi::OsStrExt;
use std::path::Path;
use std::ptr;

#[link(name = "kernel32")]
unsafe extern "system" {
    fn LoadLibraryExW(path: *const u16, file: *mut c_void, flags: u32) -> *mut c_void;
    fn GetProcAddress(module: *mut c_void, name: *const c_char) -> *const c_void;
    fn FreeLibrary(module: *mut c_void) -> i32;
}

type Call = unsafe extern "C" fn(*const c_char, i32, *const *const c_char, *mut *mut c_char) -> i32;
type Free = unsafe extern "C" fn(*mut c_char);

struct Module(*mut c_void);

impl Module {
    fn symbol(&self, name: &CStr) -> io::Result<*const c_void> {
        let address = unsafe { GetProcAddress(self.0, name.as_ptr()) };
        if address.is_null() {
            Err(Error::last_os_error())
        } else {
            Ok(address)
        }
    }
}

impl Drop for Module {
    fn drop(&mut self) {
        unsafe { FreeLibrary(self.0) };
    }
}

pub enum Arg<'a> {
    Nil,
    Int(i64),
    Text(&'a str),
}

#[derive(Debug, PartialEq, Eq)]
pub enum Value {
    Nil,
    Int(i64),
    Text(String),
    Void,
}

pub struct Library {
    _module: Module,
    call: Call,
    free: Free,
}

impl Library {
    /// # Safety
    /// Loading runs native code. The DLL must be trusted and implement RYPE
    /// ABI 1, including the ownership and lifetime rules for returned strings.
    pub unsafe fn open(path: impl AsRef<Path>) -> io::Result<Self> {
        let path = path.as_ref().canonicalize()?;
        let wide: Vec<u16> = path.as_os_str().encode_wide().chain([0]).collect();
        // Limit dependency lookup to the DLL directory and System32.
        let handle = unsafe { LoadLibraryExW(wide.as_ptr(), ptr::null_mut(), 0x100 | 0x800) };
        if handle.is_null() {
            return Err(Error::last_os_error());
        }
        let module = Module(handle);
        let call = module.symbol(c"rype_call")?;
        let free = module.symbol(c"rype_free")?;
        // The trusted DLL provides these signatures. Keep it loaded for the
        // entire lifetime of both pointers, including error paths.
        Ok(Self {
            _module: module,
            call: unsafe { std::mem::transmute::<*const c_void, Call>(call) },
            free: unsafe { std::mem::transmute::<*const c_void, Free>(free) },
        })
    }

    pub fn call(&self, name: &str, args: &[Arg<'_>]) -> io::Result<Value> {
        let count = i32::try_from(args.len())
            .map_err(|_| Error::new(ErrorKind::InvalidInput, "too many RYPE arguments"))?;
        let name = CString::new(name)?;
        let mut storage = Vec::with_capacity(args.len());
        for arg in args {
            storage.push(match arg {
                Arg::Nil => None,
                Arg::Int(value) => Some(CString::new(value.to_string())?),
                Arg::Text(text) => Some(CString::new(*text)?),
            });
        }
        let argv: Vec<_> = storage
            .iter()
            .map(|v| v.as_ref().map_or(ptr::null(), |s| s.as_ptr()))
            .collect();
        let mut out = ptr::null_mut();
        // All input buffers outlive the call. Copy the result before releasing
        // it with the matching DLL, even when the result is a diagnostic.
        let status = unsafe { (self.call)(name.as_ptr(), count, argv.as_ptr(), &mut out) };
        let text = if out.is_null() {
            None
        } else {
            let owned = unsafe { CStr::from_ptr(out).to_owned() };
            unsafe { (self.free)(out) };
            Some(
                owned
                    .into_string()
                    .map_err(|e| Error::new(ErrorKind::InvalidData, e))?,
            )
        };
        match status {
            0 => Ok(Value::Nil),
            1 => text
                .unwrap_or_default()
                .parse()
                .map(Value::Int)
                .map_err(|e| Error::new(ErrorKind::InvalidData, e)),
            2 => text
                .map(Value::Text)
                .ok_or_else(|| Error::new(ErrorKind::InvalidData, "missing RYPE string")),
            3 => Ok(Value::Void),
            _ => Err(Error::other(format!(
                "RYPE {status}: {}",
                text.unwrap_or_default()
            ))),
        }
    }
}
