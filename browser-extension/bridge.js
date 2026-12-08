export const endpoint = 'ws://127.0.0.1:18765';

export function createBridge(Socket = WebSocket, connectTimeout = 2000) {
    function exchange(method, project, onProgress = () => {}) {
        return new Promise((resolve, reject) => {
            const socket = new Socket(endpoint);
            const id = '1'; // One request per connection.
            let settled = false;
            const timer = setTimeout(() => finish(new Error('Fragmentoy connection timed out')), connectTimeout);
            function finish(error, result) {
                if (settled) return;
                settled = true;
                clearTimeout(timer);
                socket.close();
                if (error) reject(error);
                else resolve(result);
            }
            socket.addEventListener('open', () => {
                clearTimeout(timer);
                if (!method) return finish(null, true);
                const request = {version: 1, id, method};
                if (method === 'export_project') request.project = project;
                try { socket.send(JSON.stringify(request)); }
                catch { finish(new Error('Cannot send project request')); }
            });
            socket.addEventListener('message', event => {
                if (settled) return;
                try {
                    const reply = JSON.parse(event.data);
                    if (reply.version !== 1 || reply.id !== id) throw new Error('Unexpected bridge reply');
                    if (reply.status === 'pending' || reply.status === 'awaiting_user') onProgress(reply.status);
                    else if (['success', 'cancelled', 'error'].includes(reply.status)) finish(null, reply);
                    else throw new Error('Unknown bridge status');
                } catch { finish(new Error('Invalid bridge reply')); }
            });
            socket.addEventListener('error', () => finish(new Error('Fragmentoy connection failed')));
            socket.addEventListener('close', () => finish(new Error('Fragmentoy disconnected')));
        });
    }
    return {
        probe: async () => { try { return await exchange(); } catch { return false; } },
        exchange
    };
}
