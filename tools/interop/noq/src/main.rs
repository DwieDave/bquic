//! noq-certs PROGRAM DIR: who is let in with certificates and lists of revoked ones, by noq and by bquic, whose end is PROGRAM.
//! Each case runs twice, with noq at both ends and with bquic at the end that checks. DIR gets the files. Ends with 1 if they differ.
use noq::crypto::rustls::{QuicClientConfig, QuicServerConfig};
use rcgen::{BasicConstraints, CertificateParams, CertificateRevocationListParams, DnType, IsCa, Issuer, KeyPair, KeyUsagePurpose, RevokedCertParams};
use rustls::client::WebPkiServerVerifier;
use rustls::client::danger::HandshakeSignatureValid;
use rustls::crypto::{CryptoProvider, WebPkiSupportedAlgorithms, aws_lc_rs, verify_tls12_signature, verify_tls13_signature};
use rustls::pki_types::{CertificateDer, CertificateRevocationListDer, PrivateKeyDer, UnixTime};
use rustls::server::WebPkiClientVerifier;
use rustls::server::danger::{ClientCertVerified, ClientCertVerifier};
use rustls::{DigitallySignedStruct, DistinguishedName, RootCertStore, SignatureScheme};
use std::io::{BufRead, BufReader};
use std::net::{Ipv4Addr, SocketAddr};
use std::process::{Child, Command, Stdio};
use std::sync::Arc;
use std::time::Duration;

type Res<T> = Result<T, Box<dyn std::error::Error + Send + Sync>>;

const ROOT: u64 = 1;
const MIDDLE: u64 = 2;
const CLIENT: u64 = 3;
const SERVER: u64 = 4;

/// What somebody shows: the chain without the root, and the key.
struct Shows {
    chain: Vec<CertificateDer<'static>>,
    key: Vec<u8>,
}

impl Shows {
    fn key(&self) -> PrivateKeyDer<'static> { PrivateKeyDer::Pkcs8(self.key.clone().into()) }
}

/// A root, somebody in the middle, and two below that one.
struct Tree {
    root: CertificateDer<'static>,
    by_root: Issuer<'static, KeyPair>,
    by_middle: Issuer<'static, KeyPair>,
    client: Shows,
    server: Shows,
}

fn authority(name: &str, serial: u64) -> Res<CertificateParams> {
    let mut p = CertificateParams::new(Vec::<String>::new())?;
    p.is_ca = IsCa::Ca(BasicConstraints::Unconstrained);
    p.distinguished_name.push(DnType::CommonName, name);
    p.key_usages = vec![KeyUsagePurpose::KeyCertSign, KeyUsagePurpose::CrlSign];
    p.serial_number = Some(serial.into());
    Ok(p)
}

fn tree(dir: &str, prefix: &str) -> Res<Tree> {
    let (root_key, middle_key) = (KeyPair::generate()?, KeyPair::generate()?);
    let (root, middle) = (authority(&format!("{prefix}root"), ROOT)?, authority(&format!("{prefix}middle"), MIDDLE)?);
    let root_cert = root.self_signed(&root_key)?;
    let by_root = Issuer::new(root, root_key);
    let middle_cert = middle.signed_by(&middle_key, &by_root)?;
    let by_middle = Issuer::new(middle, middle_key);
    let leaf = |name: &str, serial: u64| -> Res<Shows> {
        let key = KeyPair::generate()?;
        let mut p = CertificateParams::new(vec!["localhost".to_string()])?;
        p.distinguished_name.push(DnType::CommonName, name);
        p.serial_number = Some(serial.into());
        let cert = p.signed_by(&key, &by_middle)?;
        std::fs::write(format!("{dir}/{prefix}{name}.pem"), cert.pem() + &middle_cert.pem())?;
        std::fs::write(format!("{dir}/{prefix}{name}.key"), key.serialize_pem())?;
        Ok(Shows { chain: vec![cert.der().clone(), middle_cert.der().clone()], key: key.serialize_der() })
    };
    std::fs::write(format!("{dir}/{prefix}root.pem"), root_cert.pem())?;
    let (client, server) = (leaf("client", CLIENT)?, leaf("server", SERVER)?);
    Ok(Tree { root: root_cert.der().clone(), by_root, by_middle, client, server })
}

type Lists = Vec<CertificateRevocationListDer<'static>>;

/// Lists by the root and by the middle, each with the serial numbers it names. None: no such list.
fn lists(t: &Tree, path: &str, root: Option<&[u64]>, middle: Option<&[u64]>, over: bool) -> Res<Lists> {
    let (mut all, mut text) = (vec![], String::new());
    for (by, named, over) in [(&t.by_root, root, over), (&t.by_middle, middle, false)] {
        let Some(named) = named else { continue };
        let list = CertificateRevocationListParams {
            this_update: rcgen::date_time_ymd(2025, 1, 1),
            next_update: rcgen::date_time_ymd(if over { 2025 } else { 2100 }, 1, 2),
            crl_number: 1.into(),
            issuing_distribution_point: None,
            revoked_certs: named.iter().map(|&n| RevokedCertParams { serial_number: n.into(), revocation_time: rcgen::date_time_ymd(2025, 1, 1), reason_code: None, invalidity_date: None }).collect(),
            key_identifier_method: rcgen::KeyIdMethod::Sha256,
        }
        .signed_by(by)?;
        text += &list.pem()?;
        all.push(list.der().clone());
    }
    std::fs::write(path, text)?;
    Ok(all)
}

/// Takes any certificate whose key the client has.
#[derive(Debug)]
struct Anybody(WebPkiSupportedAlgorithms);

impl ClientCertVerifier for Anybody {
    fn root_hint_subjects(&self) -> &[DistinguishedName] { &[] }
    fn verify_client_cert(&self, _: &CertificateDer<'_>, _: &[CertificateDer<'_>], _: UnixTime) -> Result<ClientCertVerified, rustls::Error> { Ok(ClientCertVerified::assertion()) }
    fn verify_tls12_signature(&self, m: &[u8], c: &CertificateDer<'_>, d: &DigitallySignedStruct) -> Result<HandshakeSignatureValid, rustls::Error> { verify_tls12_signature(m, c, d, &self.0) }
    fn verify_tls13_signature(&self, m: &[u8], c: &CertificateDer<'_>, d: &DigitallySignedStruct) -> Result<HandshakeSignatureValid, rustls::Error> { verify_tls13_signature(m, c, d, &self.0) }
    fn supported_verify_schemes(&self) -> Vec<SignatureScheme> { self.0.supported_schemes() }
}

fn provider() -> Arc<CryptoProvider> { Arc::new(aws_lc_rs::default_provider()) }

fn roots(t: &Tree) -> Res<Arc<RootCertStore>> {
    let mut store = RootCertStore::empty();
    store.add(t.root.clone())?;
    Ok(Arc::new(store))
}

fn without(choice: &str) -> bool { choice == "without" || choice == "both" }
fn own(choice: &str) -> bool { choice == "own" || choice == "both" }

fn noq_server(t: &Tree, lists: Option<&Lists>, choice: &str) -> Res<noq::Endpoint> {
    let tls = rustls::ServerConfig::builder_with_provider(provider()).with_protocol_versions(&[&rustls::version::TLS13])?;
    let tls = match lists {
        _ if choice == "unchecked" => tls.with_client_cert_verifier(Arc::new(Anybody(provider().signature_verification_algorithms))),
        Some(lists) => {
            // bquic refuses by a list that has run out; rustls only when told so.
            let mut v = WebPkiClientVerifier::builder_with_provider(roots(t)?, provider()).with_crls(lists.iter().cloned()).enforce_revocation_expiration();
            if without(choice) { v = v.allow_unknown_revocation_status(); }
            if own(choice) { v = v.only_check_end_entity_revocation(); }
            tls.with_client_cert_verifier(v.build()?)
        }
        None => tls.with_no_client_auth(),
    };
    let mut tls = tls.with_single_cert(t.server.chain.clone(), t.server.key())?;
    tls.alpn_protocols = vec![b"test".to_vec()];
    let end = noq::Endpoint::server(noq::ServerConfig::with_crypto(Arc::new(QuicServerConfig::try_from(tls)?)), local(0))?;
    let e = end.clone();
    tokio::spawn(async move {
        while let Some(incoming) = e.accept().await {
            tokio::spawn(async move {
                let Ok(conn) = incoming.await else { return };
                while let Ok((mut tx, mut rx)) = conn.accept_bi().await {
                    let Ok(data) = rx.read_to_end(1000).await else { return };
                    let _ = tx.write_all(&data).await;
                    let _ = tx.finish();
                }
            });
        }
    });
    Ok(end)
}

fn local(port: u16) -> SocketAddr { (Ipv4Addr::LOCALHOST, port).into() }

/// "connected" once a word came back, or why not.
async fn noq_call(t: &Tree, shows: Option<&Shows>, lists: Option<&Lists>, choice: &str, port: u16) -> Res<String> {
    let mut v = WebPkiServerVerifier::builder_with_provider(roots(t)?, provider());
    if let Some(lists) = lists {
        v = v.with_crls(lists.iter().cloned()).enforce_revocation_expiration();
        if without(choice) { v = v.allow_unknown_revocation_status(); }
        if own(choice) { v = v.only_check_end_entity_revocation(); }
    }
    let tls = rustls::ClientConfig::builder_with_provider(provider()).with_protocol_versions(&[&rustls::version::TLS13])?.with_webpki_verifier(v.build()?);
    let mut tls = match shows {
        Some(s) => tls.with_client_auth_cert(s.chain.clone(), s.key())?,
        None => tls.with_no_client_auth(),
    };
    tls.alpn_protocols = vec![b"test".to_vec()];
    let end = noq::Endpoint::client(local(0))?;
    end.set_default_client_config(noq::ClientConfig::new(Arc::new(QuicClientConfig::try_from(tls)?)));
    let talk = async {
        let conn = end.connect(local(port), "localhost")?.await?;
        let word = async {
            let (mut tx, mut rx) = conn.open_bi().await?;
            tx.write_all(b"word").await?;
            tx.finish()?;
            Res::Ok(rx.read_to_end(100).await?)
        };
        match word.await {
            Ok(data) if data == b"word" => conn.close(0u32.into(), b""),
            // The reason stands at the connection and not at the stream.
            _ => return Err(conn.closed().await.into()),
        }
        Res::Ok(())
    };
    Ok(match tokio::time::timeout(Duration::from_secs(10), talk).await {
        Ok(Ok(())) => "connected".into(),
        Ok(Err(e)) => e.to_string(),
        Err(_) => "no answer".into(),
    })
}

struct Bquic<'a> {
    program: &'a str,
    dir: &'a str,
}

impl Bquic<'_> {
    fn run(&self, args: &[&str]) -> Res<Child> { Ok(Command::new(self.program).args(args).stdout(Stdio::piped()).spawn()?) }

    /// What a noq client hears from bquic's server, and what that said beside its port.
    async fn serves(&self, t: &Tree, shows: Option<&Shows>, lists: &str, choice: &str) -> Res<(String, String)> {
        let mut child = self.run(&["serve", self.dir, lists, choice])?;
        let mut lines = BufReader::new(child.stdout.take().unwrap()).lines();
        let port = lines.next().ok_or("bquic's server says no port")??;
        let port = port.parse().map_err(|_| format!("bquic's server: {port}"))?;
        let heard = noq_call(t, shows, None, "strict", port).await?;
        tokio::time::sleep(Duration::from_millis(100)).await;
        child.kill()?;
        child.wait()?;
        Ok((heard, lines.map_while(Result::ok).collect::<Vec<_>>().join(", ")))
    }

    fn calls(&self, lists: &str, choice: &str, port: u16) -> Res<String> {
        let out = self.run(&["call", self.dir, lists, choice, &port.to_string()])?.wait_with_output()?;
        Ok(String::from_utf8(out.stdout)?.trim().to_string())
    }
}

#[tokio::main]
async fn main() -> Res<()> {
    let args: Vec<String> = std::env::args().collect();
    let [_, program, dir] = &args[..] else { return Err("noq-certs PROGRAM DIR".into()) };
    let (t, b) = (tree(dir, "")?, Bquic { program, dir });
    let mut differ = 0;
    let mut row = |what: String, noq: String, bquic: String| {
        let same = (noq == "connected") == (bquic == "connected");
        differ += !same as u32;
        println!("{} {what}\n     noq:   {noq}\n     bquic: {bquic}", if same { "same  " } else { "DIFFER" });
    };
    let cases: [(&str, Option<&[u64]>, Option<&[u64]>, bool); 8] = [
        ("both lists, nobody on them", Some(&[]), Some(&[]), false),
        ("only the root's list", Some(&[]), None, false),
        ("only the middle's list", None, Some(&[]), false),
        ("the middle was taken back", Some(&[MIDDLE]), Some(&[]), false),
        ("the middle was taken back, whose own list is missing", Some(&[MIDDLE]), None, false),
        ("the last was taken back", Some(&[]), Some(&[CLIENT, SERVER]), false),
        ("the last was taken back, and the root's list is missing", None, Some(&[CLIENT, SERVER]), false),
        ("the root's list has run out", Some(&[]), Some(&[]), true),
    ];
    for (n, (what, root, middle, over)) in cases.into_iter().enumerate() {
        let file = format!("lists{n}.pem");
        let all = lists(&t, &format!("{dir}/{file}"), root, middle, over)?;
        for choice in ["strict", "without", "own", "both"] {
            let server = noq_server(&t, Some(&all), choice)?;
            let noq = noq_call(&t, Some(&t.client), None, "strict", server.local_addr()?.port()).await?;
            let bquic = b.serves(&t, Some(&t.client), &file, choice).await?.0;
            row(format!("server, {choice}: {what}"), noq, bquic);
            let server = noq_server(&t, None, "strict")?;
            let port = server.local_addr()?.port();
            let noq = noq_call(&t, None, Some(&all), choice, port).await?;
            let bquic = tokio::task::block_in_place(|| b.calls(&file, choice, port))?;
            row(format!("client, {choice}: {what}"), noq, bquic);
        }
    }
    let stranger = tree(dir, "other_")?;
    let none = lists(&t, &format!("{dir}/none.pem"), Some(&[]), Some(&[]), false)?;
    for (who, shows) in [("a stranger's certificate", Some(&stranger.client)), ("a known one", Some(&t.client)), ("none", None)] {
        for choice in ["strict", "unchecked"] {
            let server = noq_server(&t, Some(&none), choice)?;
            let noq = noq_call(&t, shows, None, "strict", server.local_addr()?.port()).await?;
            let (bquic, said) = b.serves(&t, shows, "none.pem", choice).await?;
            row(format!("server, {choice}: the client shows {who}{}{said}", if said.is_empty() { "" } else { "; bquic's application sees: " }), noq, bquic);
        }
    }
    println!("{differ} differ");
    std::process::exit((differ > 0) as i32)
}
