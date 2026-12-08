const exportButton = document.getElementById('export');
const importButton = document.getElementById('import');
const status = document.getElementById('status');
function display(result) {
    exportButton.disabled = !result.canExport;
    importButton.disabled = !result.canImport;
    status.textContent = result.message;
}
async function refresh() {
    try { display(await browser.runtime.sendMessage({action: 'status'})); }
    catch { display({message: 'Bridge unavailable'}); }
}
for (const button of [exportButton, importButton]) {
    button.addEventListener('click', async () => {
        display({message: 'Transferring project…'});
        try { await browser.runtime.sendMessage({action: button.id}); }
        catch { display({message: 'Transfer failed'}); return; }
        await refresh();
    });
}
refresh();
