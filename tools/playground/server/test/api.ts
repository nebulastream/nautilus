import { setTimeout as sleep } from 'node:timers/promises';
import Fastify from 'fastify';

/** The API without a port. `environment` has to be complete before the configuration is loaded, hence the import here. */
export async function startApi(environment: Record<string, string>) {
	Object.assign(process.env, environment);
	const { registerRoutes } = await import('../src/routes/compile.js');
	const app = Fastify();
	registerRoutes(app, []);
	return {
		close: () => app.close(),
		/** Posts a request and waits for the job; a request that is refused has its `statusCode` and `error`. */
		async post(url: string, body: unknown): Promise<any> {
			const response = await app.inject({ method: 'POST', url, payload: body as object });
			const answer = response.json();
			if (response.statusCode !== 202) {
				return { statusCode: response.statusCode, ...answer };
			}
			for (;;) {
				const view = (await app.inject({ url: `/api/jobs/${answer.jobId}` })).json();
				if (view.status === 'done' || view.status === 'failed') {
					return { statusCode: 202, ...view };
				}
				await sleep(10);
			}
		},
	};
}
