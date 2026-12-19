"""Transfer managed semester directories, preserving a recovery copy and file links.

This is the production migration operation, not a test. No PDF is rendered.
"""
import argparse
import datetime as dt
import gzip
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import uuid
import xml.etree.ElementTree as ET
import zipfile
import io


def fingerprint(file):
    digest = hashlib.sha256()
    with file.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def inside(file, directory):
    return file == directory or directory in file.parents


def tree(directory):
    files = {}
    for current, folders, names in os.walk(directory, followlinks=False):
        for name in folders + names:
            entry = Path(current) / name
            if entry.is_symlink() or (hasattr(entry, 'is_junction') and entry.is_junction()):
                raise ValueError('Pasta com links: transferência interrompida para preservar os originais.')
        for name in names:
            file = Path(current) / name
            files[str(file.relative_to(directory))] = fingerprint(file)
    return files


def rebase(value, mappings):
    if not isinstance(value, str) or not Path(value).is_absolute():
        return value
    file = Path(value)
    for old, new in mappings:
        if inside(file, old):
            return str(new / file.relative_to(old))
    return value


def relocate_document(file, mappings):
    original = file.read_bytes()
    zipped = zipfile.is_zipfile(file)
    if zipped:
        with zipfile.ZipFile(io.BytesIO(original)) as archive:
            xml = archive.read('content.xml')
    elif original.startswith(b'\x1f\x8b'):
        xml = gzip.decompress(original)
    else:
        xml = original
    doc = ET.fromstring(xml)
    changed = False
    for node in doc.iter():
        for key, value in list(node.attrib.items()):
            updated = rebase(value, mappings)
            if updated != value:
                node.set(key, updated)
                changed = True
        if node.text and node.tag.rsplit('}', 1)[-1] in ('audiofile', 'filename'):
            updated = rebase(node.text, mappings)
            if updated != node.text:
                node.text = updated
                changed = True
    if not changed:
        return False
    updated_xml = ET.tostring(doc, encoding='utf-8', xml_declaration=True)
    if zipped:
        output = io.BytesIO()
        with zipfile.ZipFile(io.BytesIO(original)) as source, zipfile.ZipFile(output, 'w') as target:
            target.comment = source.comment
            for item in source.infolist():
                target.writestr(item, updated_xml if item.filename == 'content.xml' else source.read(item))
        result = output.getvalue()
    else:
        result = gzip.compress(updated_xml) if original.startswith(b'\x1f\x8b') else updated_xml
    file.write_bytes(result)
    return True


def migrate(root, base):
    config_file = root / 'profile/study-storage.json'
    lock_path = config_file.with_suffix('.json.lock')
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    try:
        lock = lock_path.open('x')
    except FileExistsError:
        raise ValueError('O armazenamento está sendo atualizado. Aguarde.')
    try:
        if os.name == 'nt':
            processes = subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-Command',
                "Get-Process xournalpp -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Path"],
                capture_output=True, text=True, creationflags=subprocess.CREATE_NO_WINDOW)
            if any(inside(Path(line.strip()), root / 'app') for line in processes.stdout.splitlines() if line.strip()):
                raise ValueError('Salve e feche o editor antes de transferir os arquivos.')
        config_bytes = config_file.read_bytes() if config_file.exists() else None
        config = json.loads(config_bytes.decode('utf-8-sig')) if config_bytes else {
            'version': 1, 'basePath': str(root / 'documents'), 'activeSemesterId': 'legacy',
            'semesters': [{'id': 'legacy', 'name': 'Segundo Semestre', 'directory': str(root / 'documents'), 'legacy': True}]}
        if config.get('version') != 1 or not config.get('semesters'):
            raise ValueError('Configuração de armazenamento inválida.')
        if not any(s.get('id') == config.get('activeSemesterId') for s in config['semesters']):
            raise ValueError('Semestre ativo inválido.')
        ids = [s.get('id') for s in config['semesters']]
        if any(not isinstance(value, str) or not value or Path(value).name != value or value in ('.', '..') for value in ids) or len(set(ids)) != len(ids):
            raise ValueError('Identificador de semestre inválido.')
        for semester in config['semesters']:
            directory = Path(semester['directory'])
            if not directory.is_absolute() or directory.is_symlink() or (hasattr(directory, 'is_junction') and directory.is_junction()):
                raise ValueError('Caminho de semestre inválido.')
        old_roots = [Path(s['directory']).resolve(strict=True) for s in config['semesters']]
        if len(set(old_roots)) != len(old_roots) or any(inside(a, b) for a in old_roots for b in old_roots if a != b):
            raise ValueError('Pastas de semestres sobrepostas.')
        if any(inside(base, old) or inside(old, base) for old in old_roots):
            raise ValueError('Escolha uma pasta separada do armazenamento atual.')
        if inside(base, root / 'app') or inside(base, root / 'profile') or inside(base, root / 'backups'):
            raise ValueError('Escolha uma pasta de documentos, fora dos arquivos internos do aplicativo.')
        base.mkdir(parents=True, exist_ok=True)
        mappings, snapshots, recovery = [], [], []
        for semester, old in zip(config['semesters'], old_roots):
            name = 'Segundo Semestre - Archey Notes' if semester.get('legacy') else old.name
            if not name or Path(name).name != name:
                raise ValueError('Nome de pasta inválido.')
            for index in range(1, 1001):
                destination = base / (name if index == 1 else f'{name} ({index})')
                try:
                    destination.mkdir()
                    break
                except FileExistsError:
                    continue
            else:
                raise ValueError('Não foi possível criar uma pasta exclusiva.')
            mappings.append((old, destination))
            snapshots.append(tree(old))
        receipt_id = dt.datetime.now().strftime('%Y%m%d-%H%M%S-') + uuid.uuid4().hex[:8]
        backup = root / 'backups/storage' / receipt_id
        backup.mkdir(parents=True)
        if config_bytes:
            (backup / 'study-storage.json').write_bytes(config_bytes)
        legacy_catalog = root / 'profile/study-library/catalog.json'
        legacy_bytes = legacy_catalog.read_bytes() if legacy_catalog.exists() else None
        if legacy_bytes:
            (backup / 'legacy-catalog.json').write_bytes(legacy_bytes)
        rewritten = 0
        for semester, (old, new), hashes in zip(config['semesters'], mappings, snapshots):
            shutil.copytree(old, new, dirs_exist_ok=True)
            if tree(new) != hashes or tree(old) != hashes:
                raise ValueError('Os arquivos mudaram durante a transferência. O local anterior continua ativo.')
            for relative in hashes:
                if Path(relative).suffix.lower() == '.xopp':
                    rewritten += int(relocate_document(new / relative, mappings))
            catalog_file = new / '.archey/catalog.json'
            catalog = json.loads(legacy_bytes.decode('utf-8-sig')) if semester.get('legacy') and legacy_bytes else (
                json.loads(catalog_file.read_text(encoding='utf-8-sig')) if catalog_file.exists() else {'version': 1, 'subjects': []})
            for subject in catalog['subjects']:
                for chapter in subject['chapters']:
                    for document in chapter['documents']:
                        document['path'] = rebase(document['path'], mappings)
            catalog_file.parent.mkdir(parents=True, exist_ok=True)
            catalog_file.write_text(json.dumps(catalog, ensure_ascii=False, indent=2), encoding='utf-8')
            semester['directory'] = str(new)
            semester.pop('legacy', None)
        # Check all sources again before committing the new active locations.
        for (old, new), hashes in zip(mappings, snapshots):
            if tree(old) != hashes:
                raise ValueError('Um arquivo foi alterado durante a transferência. Feche o editor e tente novamente.')
        if (config_file.read_bytes() if config_file.exists() else None) != config_bytes or (legacy_catalog.read_bytes() if legacy_catalog.exists() else None) != legacy_bytes:
            raise ValueError('A configuração mudou durante a transferência; operação não ativada.')
        config['basePath'] = str(base)
        (backup / 'transfer-plan.json').write_text(json.dumps({
            'originalLocations': [str(old) for old, new in mappings],
            'newLocations': [str(new) for old, new in mappings],
            'sourceHashes': snapshots,
            'destinationHashes': [tree(new) for old, new in mappings],
            'rebasedDocuments': rewritten,
        }, ensure_ascii=False, indent=2), encoding='utf-8')
        temporary = config_file.with_suffix('.json.' + uuid.uuid4().hex + '.tmp')
        temporary.write_text(json.dumps(config, ensure_ascii=False, indent=2), encoding='utf-8')
        os.replace(temporary, config_file)
        # Never delete originals. Rename them into the recovery area when the
        # filesystem permits it; otherwise retain them at their original path.
        for semester, (old, new), hashes in zip(config['semesters'], mappings, snapshots):
            preserved = backup / semester['id']
            try:
                os.rename(old, preserved)
            except OSError:
                preserved = old
            recovery.append({'original': str(old), 'recovery': str(preserved), 'active': str(new), 'originalHashes': hashes})
        receipt = {'backup': str(backup), 'files': sum(len(s) for s in snapshots), 'rebasedDocuments': rewritten,
                   'recovery': recovery, 'activeDirectory': str(next(s for s in config['semesters'] if s['id'] == config['activeSemesterId'])['directory'])}
        (backup / 'receipt.json').write_text(json.dumps(receipt, ensure_ascii=False, indent=2), encoding='utf-8')
        return {'backup': str(backup), 'files': receipt['files'], 'activeDirectory': receipt['activeDirectory']}
    finally:
        lock.close()
        lock_path.unlink()


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--root', required=True)
    parser.add_argument('--base', required=True)
    args = parser.parse_args()
    try:
        print(json.dumps(migrate(Path(args.root).resolve(strict=True), Path(args.base).resolve()), ensure_ascii=False))
    except Exception as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
